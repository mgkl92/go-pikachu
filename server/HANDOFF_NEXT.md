# 现状摘要（唯一，每次开工必读）

> 入口是 `HANDOFF.md`（分工/基线/当前任务）；本文件是**唯一现状摘要**：
> §1 现状、§5 下一步、§8 环境与坑。证据流水账在 `NEXT_STEP.md`。

> 这是摘要，不是历史。细节按行号去 `HANDOFF_M6.md` 取；推导过程**不要读**，
> 用 §7 的 grep 定位（`NEXT_STEP.md` 有 390 KB / 110 节，读了会吃光上下文）。

---

## 1. 现状（一句话）

**B7 收尾实况（2026-12-22，代码+真机结果已定）**：
- **协议/持久化**：已提交 `5a234da feat(m33)`（M33 任务状态机/`EnsureHomeTasks` dirty/
  `0x514D` pre-push `0x514C`/`PlanRandom72` 72专场/升星石 family 混 type/mega 基础精灵行/
  mirror 模板星级与质量保持/Type-94·106 拆行/`WriteRewardInfo` 精灵行顺序/`0x28AC`），
  `44b6ac1 docs(b7)` 已记录 up_stage 不可达。当前验证链：build / `--self-test` /
  ctest 1/1 全绿，`vertical_slice` **418 ×2**，`persistence_check` **266**（phase 63
  重写），`stub_report --no-log` **259/997**，schema **v52**。
- **arm64 原 UI**：M33 家园任务大厅/悬赏/`0x514D` 状态机/魔藤战斗生产领奖/积分兑换
  通过；`cs_home_up_stage 0x5145` 不可达（唯一调用点
  `PM_LayerHomeLandBook::onLevelUpClick`，面板只在 `PM_LayerHomeMainStruct::onWorkBookClick`
  打开而 struct 只由该面板关闭/`toGoHome` 创建；`PM_LayerHome::initFunctions` 无 401
  绑定，主城 UI 树无 401/家园节点，仅种植园建筑；截图
  `artifacts/b7_20261221/m33_up_stage_main_city_20261222.jpg`）。103 合成炉全部子面板
  （随机/72专场/批量/mega/mirror/升星石/阵型/训练师Z/超精灵/涅槃）原 UI 通过。
- **110 联系GM 原 UI 不可达**：角色信息面板可开/切页/关但无可见 GM 入口；CCB 有
  `onConnectGM`/`new_btn_gm01.png`，Frida 找到 `fn=0x16d18a8` 的 `CCMenuItemImage`
  （tap=(915,1025)，enabled=1）但上层 `CMenu` 的父 `CCNode` `visible=0`，重叠区
  ThemeBoss（`fn=0x16d2104`，tap=(904,995)）接走点击只发 `0x4859`；新聊天面板无
  GM/反馈 tab（旧 `TK_LayerChatList` 屏外 (1552,771)）；日志无 `0x2794/0x2796`、
  `feedback` 写入 0。截图 `m32_feedback_role_info_no_entry_20261222.jpg` /
  `m32_feedback_chat_tabs_no_gm_20261222.jpg`，不记通过。
- 文档同步：`M33_HOME_TASK_CIRRUS.md`（状态机/phase 63/418·266/arm64 记录）、
  `M30_COMBINE.md`（全部子面板/协议修复）、`M32_FEEDBACK.md`（不可达证据）、
  `M7_PERSISTENCE.md`、`ARM64_CHECKLIST.md`、`PLAN_B.md`（session 68）、`NEXT_STEP.md`。
  验收后环境恢复原 12381 + `/tmp/pkq_b7.db`（schema v52），见 NEXT_STEP 2026-12-22。

**上一轮（2026-12-21，B7 原 UI 修正：404 刷新激活任务 + 任务卡/挑战/领取）**：**404 膜拜原 UI 全流程通过；修复「刷新」按钮只存在于任务卡但服务端拒绝激活任务的真实 bug（无 schema 变更，仍 v52）**：
- 根因：`TK_LayerUnionOrz` 的「刷新」按钮只画在激活任务卡上，`onUpdateTaskClicked` 发
  `cs_family_worship type=2`；旧 `OnFamilyWorship` 在 `worship_task_id != 0` 时直接回
  result 6，原 UI 永远无法刷新。修正 type2：金币足够且有下一条可换任务时扣 1000 金币、
  替换激活任务并清 fought/reward，pre-push `0x4E8C` 移除旧行再回包、后推新行；无其它
  任务/金币不足仍拒绝。文件 `src/world.cpp`（`OnFamilyWorship`）。
- 断言：`tools/vertical_slice.py` 新增 fresh role `account+"w404r"` 断言（61001 激活时
  type2 -> 61002、金币 -1000、diamond 不变、`info 1/1/5`、`rows=[(61002,3,1)]`、
  推 0x4e8c + 钱包），当前 **415 ×2**；`tools/persistence_check.py` 新增 phase 76
  （61001 -> active refresh 61002、DB `(61002,2,0,0,99000)`/guild `(1,5)` 跨 SIGKILL
  保持），当前 **264**；`stub_report --no-log` **259/997**；build/self-test/ctest 1/1 全绿。
- arm64 原 UI：副本 `/tmp/pkq_b7_m31ui.db`（role1 gold=98236974、diamond=20000、激活
  61001/seq16、guild pool=10000）→ 公会 `(888,1722)` → 钻石神殿 `(853,388)`；点刷新实收
  `0x343a in=1B -> 0x343b out=6B`，日志
  `family worship role=1 type=2 ok task=64001 from=61001 gold=98235974`，推 pre `0x4e8c`
  + `0x277d/0x277f/0x27c3` + `0x4e8c`，任务卡变「以武会友」；开始挑战
  `0x343c in=0B -> 0x343d out=238B`（damage=487 reward=4 pool=10000）→ 跳过/结算/确定；
  重开卡片 `奖励 *4、1/1`，领取 `0x4e89 in=5B -> 0x4e8a out=13B`（diamond=4），DB role
  `gold=98235974, diamond 20000->20004, worship_task_id=0, seq=17`，guild pool
  `10000->9996`，`task(1,64001)=4`；截图
  `artifacts/b7_20261221/m31_worship_task_refresh_20261221.jpg` /
  `m31_worship_fight_20261221.jpg` /
  `m31_worship_claim_ready_20261221.jpg` /
  `m31_worship_claimed_20261221.jpg`；验收后恢复 12381 `/tmp/pkq_b7.db`（schema 52）。
- 同步：`M31_WORSHIP.md` / `ARM64_CHECKLIST.md`（404 勾选 + 记录）/
  `M7_PERSISTENCE.md` / `PLAN_B.md`（session 67）/ `NEXT_STEP.md`。
- B7 未勾项剩 3 项：103 其余子面板、110 联系GM 入口、家园 7 条子操作。

**上一轮（2026-12-21，B7 原 UI 推进：109 商店补齐）**：**109 商店面板、双子商店刷新、种子列表、支付页刷新与启动限次原 UI 通过（无代码/schema 变更，仍 v52）**：
- 公会大厅 → 公会商店 `TK_ShopMain`/`PM_UnionShop`（6 类商店/常规/限时打折）：
  「限时打折」点刷新实收 `0x29e0 in=2B -> 0x29e1 out=1461B`，日志
  `[world] shop refresh role=1 shop=50000 refresh=1797883348`，推 `0x2778`；DB
  `union_coin 1000->950`、`shop_refresh(1,50000)=1797883348`，重进显示 950 与
  `05时50分...后刷新`。截图 `artifacts/b7_20261221/m28_shop_union_panel_20261221.jpg`、
  `m28_union_refresh_20261221.jpg`。
- 神秘商店 `TK_ShopMystery` 点刷新实收 `0x29e0 in=2B -> 0x29e1 out=85B`，日志
  `shop refresh role=1 shop=6666 refresh=1797883392` + 推 `0x277d/0x277f/0x27c3`；
  DB `diamond 20000->19950`、`shop_refresh(1,6666)=1797883392`，重进显示 19950；
  截图 `m28_mystery_refresh_20261221.jpg`。
- 主城右滑 → 种植园 `(469,1399)` 进家园实收 `0x29e7 in=0B -> 0x29e8 out=72B`
  （`[world] shop seed rows=5`）；点左上「商店」打开 `PM_LayerHomeShop` 再次实收
  `0x29e7->0x29e8 out=72B`，5 行种子（魔法金豆/海星紫晶/神奇果豆/觉醒矿晶/进阶矿晶，
  price=0 与 XML 一致）；截图 `m28_seed_shop_20261221.jpg`。
- 主城顶部充值 `(965,466)` 打开 `PM_ShopPay`，实收 `0x2ebc in=0B -> out=4B`（0x2793）
  并二次触发 `0x4895 in=4B -> 0x4896 out=8B`（`titleboss discount ticket info ...
  rows=0/0`），8 档充值卡「可用代金券：0」；加载期自动 `0x2657 -> 0x2658 out=2B`；
  截图 `m28_pay_page_20261221.jpg`。
- `cs_shop_family_limit_info/lilmit_buy` 在 readable 无 UI 调用点（`PM_UnionShopInfo`
  仅 sc 行模型），协议/持久化断言覆盖；`0x29ec` 未点支付按钮。基线不变：
  `vertical_slice` **414 ×2**、`persistence_check` **263**、`stub_report --no-log`
  **259/997**；schema 仍 v52；验收后恢复原 12381 服务与 `/tmp/pkq_b7.db`
  （`[db] schema at version 52 (was 52)`）。规格 `M28_SHOP_FULL.md`。
- B7 未勾项剩 3 项：103 其余子面板、110 联系GM 入口、家园 7 条子操作。

**更早（2026-12-21，B7 原 UI 推进）**：**115 分解炉原 UI 提交闭环 + 103 合成炉随机合成原 UI 闭环 + 零金币成本 bug 修复（无 schema 变更，仍 v52）**：
- 115：`PM_LayerResolveMain` 选 5 星「精灵王的手表」→ `0x2994 in=11B -> out=26B`
  （`[world] item decompose ... badge=819 resolve=124 items=1`），奖励弹窗
  徽章 819 / 奥义结晶 124 / 超级能量源矿 18；DB 消耗 15618、增 20104×18，徽章
  2220→3039、resolve_coin 0→124；截图 `artifacts/b7_20261221/m29_decompose_*`。
- 103：`PM_LayerComposeMain` 随机合成本地 5×3 星装备时暴露服务端把
  `xml/item/RandomCombine` Item star1..4 的合法 0 成本当成非法；加
  `Catalog::HasRandomCombineCost` 并在 `PlanRandomCombine` 用存在性校验。修复后
  原 UI 实收 `0x3391 in=46B -> out=1B`、`0x3394 out=13B`，日志
  `[world] combine do role=1 kind=2 p2=0 p3=2 n=5 gold=0 gers+0 items+1`，奖励
  「兔」品阶+4；DB 消耗 10314..10318、新增 20303；截图 `m30_compose_random_*`。
- 断言/基线：`vertical_slice` 新增 1 条零金币 category-2 3 星随机合成，当前
  **414 ×2**（同库重启 `m30zeroa`/`m30zbb2` 全绿）；`persistence_check` **263**、
  `stub_report --no-log` **259/997** 不变；build / `--self-test` / ctest 1/1 全绿。
- B7 未勾项剩 3 项：103 其余子面板、110 联系GM 入口、家园 7 条子操作。
  规格更新 `M29_DECOMPOSE.md` / `M30_COMBINE.md`。

**最新协议切片（2026-12-21）**：**M45 拳动信息（`0x5CF9→0x5CFA`）已完成协议级 + 持久化断言 + arm64 原 UI 验收（无 schema 变更，仍 v52）**：
- `cs_punch_info 0x5CF9`（空体）STUB 改为只读真实 handler：按
  `PM_PunchManager::sc_punch_info @0x1c94858` 输出
  `u32 startTime + u32 endTime + u8 fightCount + u16 n1 + n1×{u64 roleID}
  + u16 n2 + n2×{u32 monsterID,u8 p1,u8 p2,u8 visible}`；本服无拳动活动模型，
  关闭态回 13 字节全 0（start/end/fightCount=0、两组列表为空）。
- 无 `frame.hpp`/`protocol.yaml`/`--self-test`/schema/迁移改动；不写库。
- 断言：`vertical_slice` **413 ×2**（+1 条 M45，同库重启服务后 `m45aa1`/`m45bb2`
  各跑一遍全绿）、`persistence_check` **263**（phase 75 一条跨 SIGKILL）、
  `stub_report --no-log` **259 implemented / 997 stubs**；build / `--self-test` / ctest 1/1 全绿。
- arm64 原 UI：`/tmp/pkq_m45_ui.db` 副本 + `build/libgame_fix28.so`
  `m5_launch.sh` 冷启动 `M5 PASS (error get=0)`；到主城期间客户端 3 次主动发
  `0x5CF9`，实收 `0x5cf9 in=0B -> out=13B`（日志 3 次
  `[world] punch info role=1 open=0 fights=0 ranks=0 icons=0`），主城正常渲染、
  活动入口按关闭态隐藏、无 SIGSEGV；截图 `artifacts/m45_punch_info_20261221.png`；
  验收后恢复原 12381 服务与 `/tmp/pkq_b7.db`。规格 `M45_PUNCH_INFO.md`。

**上一轮（2026-12-21）**：**M44 王者Boss折扣券信息（`0x4895→0x4896`）已完成协议级 + 持久化断言 + arm64 原 UI 验收（无 schema 变更，仍 v52）**：
- `cs_titleboss_discount_ticket_info 0x4895`（请求 `u32 selector`）STUB 改为真实只读 handler：
  按 `PM_ThemeBossManager::sc_titleboss_discount_ticket_info @0x1d05310` 输出
  `u32 scalar + u16 n1 + 行 + u16 n2 + 行`（行 `{u64 ticketID,u32 configID,u32 usedFlag,
  u32 field3,u32 field4,u8 state}`）；本服无折扣券持有模型，回 8 字节全 0 空帧。
- 无 `frame.hpp`/`protocol.yaml`/`--self-test`/schema/迁移改动；不写库。
- 断言：`vertical_slice` **412 ×2**（+1 条 M44）、`persistence_check` **262**（phase 74 一条跨 SIGKILL）、
  `stub_report --no-log` **258 implemented / 998 stubs**；build / `--self-test` / ctest 1/1 全绿。
- arm64 原 UI：主城顶部充值入口 `PM_ChargeEntry (965,466)` 打开充值面板，实收
  `0x4895 in=4B→0x4896 out=8B`，日志 `[world] titleboss discount ticket info role=1 selector=0 rows=0/0`，
  8 张充值卡均显示「可用代金券：0」无 SIGSEGV；截图
  `artifacts/m44_titleboss_discount_tickets_20261221.png`；验收后恢复原 12381 服务与
  `/tmp/pkq_b7.db`。规格 `M44_TITLEBOSS_DISCOUNT_TICKET_INFO.md`。

**上一轮（2026-12-21）**：**M43 好友搜索（`0x2DC8→0x2DC9`）已完成协议级 + 持久化断言 + arm64 原 UI 验收（无 schema 变更，仍 v52）**：
- `cs_friend_explore 0x2DC8`（请求 `string` = `u16 len + bytes`）STUB 改为真实只读 handler：
  按 `TK_FriendManager::parseExploreFriend @0x1d7485c` 输出 `u16 n` + n 行
  `{u32 roleID,u8 isMale,u16 level,u8 title,string name,u128 fightPower,u32 logoutTime,
  string location,u32 head,u8 canAdd}`；用 `LoadArenaRivals` 排除自己并按名字子串过滤，
  本服其它 role 都是好友故 `canAdd=0`。
- 无 `frame.hpp`/`protocol.yaml`/`--self-test`/schema/迁移改动；不写库。
- 断言：`vertical_slice` **411 ×2**（+1 条 M43）、`persistence_check` **261**（phase 73 一条跨 SIGKILL）、
  `stub_report --no-log` **257 implemented / 999 stubs**；build / `--self-test` / ctest 1/1 全绿。
- arm64 原 UI：`create(0)` 打开 `PM_LayerFriend` → 添加好友页搜索 `vsi2742` 实收
  `0x2dc8 in=9B→0x2dc9 out=46B`，日志 `[world] friend explore role=1 query=vsi2742 rows=1`，
  原列表画出 `vsi2742 / 在线 / 等级:3 / 战斗力:1.99千`；截图
  `artifacts/m43_friend_explore_20261221.png`；验收后恢复原 12381 服务与 `/tmp/pkq_b7.db`。
  规格 `M43_FRIEND_EXPLORE.md`。

**上一轮（2026-12-21）**：**M42 好友添加列表（`0x2DBA→0x2DBB`）已完成协议级 + 持久化断言 + arm64 原 UI 验收（无 schema 变更，仍 v52）**：
- `cs_friend_get_add_list 0x2DBA`（空体 → `0x2DBB`）STUB 改为真实只读 handler：
  按 `TK_FriendManager::parseExploreFriend @0x1d7485c` 输出 `u16 n`（当前 `n=0`）+ n 行
  `{u32 roleID,u8 isMale,u16 level,u8 title,string name,u128 fightPower,u32 logoutTime,
  string location,u32 head,u8 canAdd}`；本服“其它每个 role 都是好友”，推荐列表为空。
- 无 `frame.hpp`/`protocol.yaml`/`--self-test`/schema/迁移改动；不写库。
- 断言：`vertical_slice` **410 ×2**（+1 条 M42）、`persistence_check` **260**（phase 72 一条跨 SIGKILL）、
  `stub_report --no-log` **256 implemented / 1000 stubs**；build / `--self-test` / ctest 1/1 全绿。
- arm64 原 UI：`create(0)` 打开 `PM_LayerFriend` → 点「添加好友」`(336,461)` 实收
  `0x2dba in=0B→0x2dbb out=2B`，日志 `[world] friend add list role=1 rows=0`，标签页空列表无 SIGSEGV；
  截图 `artifacts/m42_friend_add_list_20261221.png`；验收后恢复原 12381 服务与 `/tmp/pkq_b7.db`。
  规格 `M42_FRIEND_ADD_LIST.md`。

**上一轮（2026-12-21）**：**M41 ItemManager 装备升/降装已完成协议级 + 持久化断言 + arm64 原 UI 验收（schema v52，新增 `item_equip` 表）**：
- 两条 STUB 改为真实 handler，均相邻 +1（`frame.hpp` / `protocol.yaml` / `--self-test` 无需改）：
  `cs_item_down_equip 0x2971→0x2972 {u64 gerID,u8 pos}`、`cs_item_up_equip 0x2973→0x2974 {u64 gerID,u8 pos,u64 itemUID,u64 oldGerID}`；
  状态码 1 ok / 2 no item / 3 no ger / 4 bad pos / 5 save fail；位置校验精灵 1..65、训练师（gerID=1000）
  `0x6f..0x72 / 0x79..0x7e / 0x83..0x8e`；装备覆盖同槽旧件、卸下按 `(gerID,pos)` 找记录。
- 持久化：`Role::equips`（`item_id -> EquipRecord`）+ `equips_dirty`；schema v51→v52 建
  `item_equip(role_id,item_id,ger_id,pos)` PK `(role_id,item_id)` + `UNIQUE(role_id,ger_id,pos)`；
  v51 迁移给拥有 3503 且有精灵的旧角色补种 `3503@33`；`ConsumeItem` 归零同步删装备行；
  `PushBagRefresh` 在 `0x296D` 后补推全量装备；`OnGerPosList` 按 `equips` 枚举首发精灵全部装备。
- 断言：`vertical_slice` **409 ×2**（+1 条 M41，同库重启双账号全绿；注意两账号前 6 位不能相同，
  否则膜拜公会名截断碰撞会误失败）、`persistence_check` **259**（M41 净 +4；phase 71 五条：down/up 跨 SIGKILL、
  第二次 SIGKILL 保持、v50→v52 迁移改造、v51→v52 新增迁移）、`stub_report --no-log` **255 implemented / 1001 stubs**；
  build / `--self-test` / ctest 1/1 全绿。规格 `M41_ITEM_EQUIP.md`。
- arm64 原 UI 验收：`build/libgame_fix28.so` + `/tmp/pkq_b7.db` 副本 `/tmp/pkq_m41_ui.db`；
  装备升装 `0x2973 in=25B→out=18B`（10316 山羊角装到 ger1@pos4，原 `PM_LayerGeneralItemList`）；
  阵型宝石面板（布阵 → 首发宝石槽 `(132,808)`）点「卸下」`(953,1844)` 实收
  `0x2971 in=9B→out=10B`。**本轮真机发现并修复**：`0x2972` 第二字段必须回 **gerID**（客户端
  `sc_item_down_equip @0x1da9fc8` 按 `ItemData::getItemGerID()==字段` 匹配并清槽，原先误回 itemUID
  导致服务端/DB 已删但客户端槽位不更新）；修正后 UI 槽位清空、有效星级 1→0、`1/4→0/4`。测试副本
  预置 Type106 阵型宝石 `14101 火魂石LV.1`（旧 3503 是 Type65 技能宝石，原 UI 阵型宝石列表只筛 Type106，
  故测试夹具需要真实品类宝石）。截图 `artifacts/m41_formation_equip_20261221.png`、
  `artifacts/m41_gem_down_before_20261221.png`、`artifacts/m41_gem_down_after_20261221.png`；
  验收后恢复 12381 原服务，`/tmp/pkq_b7.db` 启动时完成 v51→v52 迁移。

**上一轮（2026-12-21）**：**M40 StoneWar（符文争夺战）基础信息帧已完成协议级 + 持久化断言 + arm64 原 UI 加载阶段验收（无 schema 变更，仍 v51）**：
- 未实现桩中调用者最多（10 callers）的 `cs_stone_info 0x2A95→0x2A96`（空体 → 19 字节默认帧）改为真实 handler；
  帧布局：`u8 isopen, u32 protectEndTime, u16 restAttackTimes, u16 maxAttackTimes, u32 nextRestTime, u16 restProtectTimes, u16 chipCount + StoneChips rows, u16 tenFightUnlockLv`，当前全部为 0。
- 无 schema/迁移/`frame.hpp`/`protocol.yaml`/`--self-test` 改动，无写库。
- 断言：`vertical_slice` **408 ×2**（+1 条 M40，同库重启服务后 vs1/vs2 全绿）、
  `persistence_check` **255**（phase 70 一条：SIGKILL 前后默认帧与角色快照一致）、
  `stub_report --no-log` **253 implemented / 1003 stubs**；build / `--self-test` / ctest 1/1 全绿。
- arm64 原 UI 加载阶段：冷启动时客户端自动发送 `0x2A95 in=0B -> 0x2A96 out=19B`
  （`[world] stone info role=1 open=0 chips=0`），`frida_loading_trace2.py` 观察到 `recv sc=0x2a96` 后正常进主城；
  从 `试炼` 页滚动到「符文争夺」时客户端在 `PM_NodeEntranceIndexUnit::checkWarning` 发生列表单元格 SIGSEGV
  （在点击该行之前，未取得主面板截图）；验收后恢复原 12381 服务。规格 `M40_STONEWAR_INFO.md`。

**上一轮（2026-12-21）**：**M39 公会申请/搜索/日志/邀请已完成协议级 + 持久化断言 + arm64 原 UI 日志面板验收（无 schema 变更，仍 v51）**：
- 六个 STUB 改为真实 handler，全部相邻 +1（`frame.hpp` / `protocol.yaml` / `--self-test` 无需改）：
  `cs_family_cancel_join 0x33FF→0x3400`（u32 familyID → status/flag/familyID）、
  `cs_family_agree_join 0x3401→0x3402`（u32 roleID → status，成功再回 unused u8 + PM_FamilyInfo 行）、
  `cs_family_refuse_join 0x3403→0x3404`（u32 roleID → status，成功再回 unused u8）、
  `cs_family_get_log_list 0x3412→0x3413`（空体 → 空体）、
  `cs_family_search_by_family_name 0x341B→0x341C`（原始名字字节 → status，成功再回 u16 count + PM_FamilySummary 行）、
  `cs_family_invite_request 0x3451→0x3452`（u32 roleID → status）。
- `agree_join` 复用 `JoinGuild` 写 `guild_member`（会长、无公会目标、人数 <50），其余只读/ack；无待审申请表。
- 断言：`vertical_slice` **407 ×2**（+4 条 M39，同库重启服务后 vs1/vs2 全绿）、
  `persistence_check` **254**（phase 69 两条：日志/搜索/邀请/拒绝/取消/同意 + SIGKILL 后成员与搜索/SQLite 一致）、
  `stub_report --no-log` **252 implemented / 1004 stubs**；build / `--self-test` / ctest 1/1 全绿。
- arm64 原 UI 验收通过（`build/libgame_fix28.so` + `/tmp/pkq_b7.db` 副本 `/tmp/pkq_m39_ui.db`）：
  `m5_launch.sh` 冷启动通过；`TK_LayerUnionMain` 点左侧 `动态` 打开 `PM_LayerUnionLog`，
  实收 `0x3412 in=0B -> 0x3413 out=0B`（`family get_log_list role=1 guild=1 rows=0`），无 SIGSEGV；
  截图 `artifacts/m39_guild_log_20261221.png`。搜索/邀请/同意/拒绝/取消申请入口需无公会账号或待审行，
  由协议+持久化断言覆盖；验收后恢复原 12381 服务。规格 `M39_GUILD_APPLY_SEARCH_LOG.md`。

**早前（2026-12-21）**：**M38 公会管理写命令已完成协议级 + 持久化断言 + arm64 原 UI 公告/口号写帧验收（无 schema 变更，仍 v51）**：
- 五个 STUB 改为真实 handler，全部相邻 +1（`frame.hpp` / `protocol.yaml` / `--self-test` 无需改）：
  `cs_family_kick 0x3407→0x3408`（u32 roleID → u8 status；成功再回 u8 + PM_FamilyInfo 行）、
  `cs_family_change_notice 0x340D→0x340E`（string → u8 status；成功再回 u8 + string，会长且 ≤200B）、
  `cs_family_change_member_power 0x341D→0x341E`（u32 roleID + u16 power/title 1 转让 / 2 升副会 / 3 降成员 → u8 1 成功）、
  `cs_family_owner_impeach 0x3434→0x3435`（空体 → u8 1 成功，非会长成员弹劾后成为新会长）、
  `cs_family_change_slogan 0x3438→0x3439`（同公告，写 `guild.slogan`）。
- 断言：`vertical_slice` **403 ×2**（+5 条 M38，同库重启服务后 vs1/vs2 全绿）、
  `persistence_check` **252**（phase 68 两条：公告/口号、升副会 `[2,4]`/降职、转让拒绝、弹劾与转回、踢人 + SIGKILL 后回包/SQLite 行一致）、
  `stub_report --no-log` **246 implemented / 1010 stubs**；build / `--self-test` / ctest 1/1 全绿。
- arm64 原 UI 验收通过（`build/libgame_fix28.so` + `/tmp/pkq_b7.db` 副本 `/tmp/pkq_m38_ui.db`）：
  `m5_launch.sh` 冷启动通过；原面板 `TK_LayerUnionNoticeChange` 点确定实收
  `0x340D in=10B -> 0x340E out=12B`（status=0，DB `guild.notice` 更新）；
  `TK_LayerUnionManager` → `公会口号` → `TK_LayerUnionChangeSlogan` 点确定实收
  `0x3438 in=32B -> 0x3439 out=34B`（status=0）；截图 `artifacts/m38_guild_notice_20261221.png`。
  踢人/职位/弹劾按钮未逐项 UI 点击，由协议+持久化断言覆盖；验收后恢复原 12381 服务。规格 `M38_GUILD_MANAGEMENT.md`。

**上一轮（2026-12-21）**：**M37 公会成员权限与弹劾列表基础帧已完成协议级 + 持久化断言 + arm64 原 UI 验收（无 schema 变更，仍 v51）**：
- 三个只读 STUB 改为真实 handler，全部相邻 +1（`frame.hpp` / `protocol.yaml` / `--self-test` 无需改）：
  `cs_family_get_member_power 0x3426→0x3427`（u16 count + count×u8：会长 `[1..7]`、副会 `[2,4]`、普通成员/无公会空）、
  `cs_family_impeach_list 0x344C→0x344D`（无公会 `u8 allowed=0`；有公会 `allowed=1` + 所有非会长 roleID 列表）、
  `cs_family_request_list 0x340F→0x3410`（固定 `u8 status=0 + u16 count=0`，当前入会自动通过无待审申请）。
- 断言：`vertical_slice` **399 ×2**（+3 条 M37，同库重启服务后 vs1/vs2 全绿）、
  `persistence_check` **250**（phase 67：两账号建会/入会 + SIGKILL 前后三项回包一致）、
  `stub_report --no-log` **241 implemented / 1015 stubs**；build / `--self-test` / ctest 1/1 全绿。
- arm64 原 UI 验收通过：`build/libgame_fix28.so` + `/tmp/pkq_b7.db` 副本，主城公会 → `TK_LayerUnionMain` → 成员（`TK_NodeUnionButton 0x25a`）
  实际收到 `0x344C→0x344D out=7B allowed=1 rows=1` 并打开 `TK_LayerMemberManager` / `TK_LayerUnionMemberList` 两行成员，无 SIGSEGV；
  截图 `artifacts/m37_guild_members_20261221.png`。规格 `M37_GUILD_MEMBER_POWER.md`。
- 注意：公会权限修改/踢人/弹劾提交/转让等写命令仍是 STUB；B8 剩余 1015 条协议桩只登记、不批量实现。

**上一轮（2026-12-21）**：**M36 王者争霸基础帧已完成协议级 + 持久化断言（无 schema 变更，仍 v51）**：
- 三个 STUB 改为真实 handler，全部相邻 +1（`frame.hpp` / `protocol.yaml` / `--self-test` 无需改）：
  `cs_race2_info 0x3481→0x3482`（无赛季时 11 字节空帧：u8 stage + u16 0 groups + u8 signup + u8 stageFlag + u16 0 fighters + u32 lastReplay）、
  `cs_race2_openclose 0x3485→0x3486`（u8 flag 归一化回显）、
  `cs_race2_get_fight_rec 0x3496→0x3497`（读 u32 recID，回空体触发 `PM_LayerKingRaceReplay` 重载既有 0x348C 淘汰赛行）。
- 断言：`vertical_slice` **396 ×2**（+1 条 M36；同库重启服务后 vs1/vs2 全绿）、
  `persistence_check` **249**（phase 66：SIGKILL 前后 ack/空赛季/淘汰赛 20 行保持、角色快照不变）、
  `stub_report --no-log` **238 implemented / 1018 stubs**；build / `--self-test` / ctest 1/1 全绿。规格 `M36_KINGRACE_BASIC.md`。
- 注意：`PM_LayerKingRaceInterface::createEntryDialog` 返回 0、赛场菜单无 KingRace 项，**原 UI 入口不可达**，本轮不能做 arm64 验收；
  其余 KingRace 命令与 B8 剩余桩只登记、不批量实现。

**上一轮（2026-12-20）**：**M35 查看他人信息 / 角色对比面板已完成协议级 + 持久化断言（无 schema 变更，仍 v51）**：
- 四个 STUB 命令改为真实 handler：`cs_ger_view_other 0x28B3→0x28B4`、`cs_ger_view_other_dtl 0x28CA→0x28CB`、`cs_team_view_other 0x34D7→0x34D8`、`cs_team_view_other_dtl 0x34D9→0x34DA`；全部相邻 +1，`frame.hpp` / `protocol.yaml` / `--self-test` 无需改。
- `ResolveHomeRole` 支持目标离线从 SQLite 读取；`WriteTeamCompare` 写 `roleID/name/level/战力(首发 attack*2+hp)/最多 8 槽 WriteGerSnapshot/空交换行`，`WriteRoleCompareDetail` 按 `PM_RoleCompareDataMgr::Read` 写 `sex=1` + 精灵 + 未建模训练师/装备/伙伴/晶体/在线属性 0 行，未知目标回结构完整空帧，`0x34D9` 回空体。`0x28CA` 两条注册链由 `World::HandleCommand` 统一命中。
- `PvpListBody` 排序把在线角色置前（其余仍 `canFight`/名次距离/role id），同库多角色并列 2000 时新账号互相可见；`vertical_slice` 同库 `vs1` 后重启服务跑 `vs2` 全绿。
- 断言：`vertical_slice` **395 ×2**（+2 条 M35；同库重启双账号全绿）、`persistence_check` **248**（phase 65 三条：SIGKILL 后离线读取角色/精灵、详情骨架、空目标）、`stub_report --no-log` **235 implemented / 1021 stubs**、build / `--self-test` / ctest 1/1 全绿。规格 `M35_VIEW_OTHER.md`；arm64 原 UI（角色对比面板）待 B7，B8 剩余 183 条桩只登记。

**上一轮（2026-12-20）**：**114 成就（`xml/task` type 3，205 行）已补齐服务端条件、type-3 推送与断言（无新增协议、无 schema 变更，仍 v51）**：
- 复用既有 `cs_task_get_info 0x4E87` / `cs_task_operate 0x4E89` 与 `task` 表；成就页签在 101 任务面板/`PM_LayerAchievementWnd`，`PM_AchievementInterface` 0x72 独立窗口当前客户端无绑定。`frame.hpp` / `protocol.yaml` / `--self-test` 无需改。
- 条件判定：205 行的 14 类条件中，`104` 通关章(100)、`300` 等级(30)、`2012` 招财(9)、`2202/2203` 世界首领晚/午伤害排名(7+7)、`2001` 战力(9，`FightPowerOf`)、`2002` 竞技场名次(9，`pvp_best_rank`)、`2005` 同时出战(4，单首发如实进度 1) 已实现；`409` 精炼 / `2201` 小伙伴 / `2207·2208·2225` 精灵转生 / `2224` VIP 无服务端模型，诚实返回 `(2,0)`。
- 推送：`0x4E8C` 新增 type 3 行，只在该连接从不可领→可领（status 3）时推一次（`SessionState::achievement_claimable` 去重；首次 `0x4E87` 重建集合），避免 `PM_TaskSystemInterface::updateTask` 重复播成就完成弹窗；`OnBattleChallenge`/`OnBattleDungeonRaids`/`OnItemUse`/`OnGerEat`/`OnGerUpRank`/`OnGerUpIntelligence`/`OnPvpFight`/`FightRealRival`/`OnRoleMultiBuyEnergy`/`OnNanmFight` 接入，状态变更先 `SaveRole`。领取走原状态机写 `task` 行 status 4。
- 断言：`vertical_slice` **393 ×2**（+3 条 114，fresh role `account+"ach114"`：205 行与条件、清第 1 章只推一次 20085 且不重复、领取 20059 与重复拒绝）、`persistence_check` **245**（phase 31 +1 条午间排名成就推送，phase 64 三条 20059 领取/DB/SIGKILL；`SCHEMA_VERSION=51` 不变）、build / `--self-test` / ctest 1/1 全绿。规格 `M34_ACHIEVEMENT.md`；arm64 原 UI（成就页签/完成弹窗）待 B7。B8 剩余 187 条协议桩覆盖仍只登记、未实施。

**上一轮（2026-12-20）**：**804/716/713 家园收尾 7 条（`PM_HomeLandManager`，schema v51）已实现并通过协议级 + 持久化断言**：
- 命令：`cs_home_up_stage 0x5145→0x5146`、`cs_home_task_info 0x514B→0x514C`、
  `cs_home_task_operate 0x514D→0x514E`、`cs_home_bounty_task_info 0x5150→0x5151`、
  `cs_home_cirrus_info 0x5152→0x5153`、`cs_home_cirrus_fight 0x5154→0x5155`、
  `cs_home_cirrus_operate 0x5156→0x5157`、`cs_home_exchange 0x5159→0x515A`；7 对全部
  相邻 +1，`frame.hpp` / `--self-test` 无需新增；`protocol.yaml` 原条目已匹配。
- 规则：`xml/home/home_state` 两阶段升阶 gate（build 1/2/3 各 10/20 级 + 20045
  990000/2500000，先扣家园点否则扣 20045）；任务种子 7 自己（101..107）+ 5 悬赏
  （201..205），开始/提交/停止（op1/2/3）与 3 个并发悬赏上限（状态 6、4=精灵不归属）；
  `PM_HomeTaskData` 全字段线序；魔藤 8 行 `PM_HomeCirrusData`，fight 设 isWin1，
  op1 耗体力 / op2 耗钻石（`needGold=1000×index`）/ op3 领奖并写 isWin3 + 图鉴/宝典 diff；
  兑换 100 点/单位发 `20045`，单侧≤1000；所有变更先 `SaveRole` 再回包，推 `0x279F`、
  `0x5142`、道具/精灵/货币帧。`sc_role_info` 字段 51 改为真实 `homeland_point`。
- schema v50→v51：`homeland` 加 `homeland_point`，新增 `home_task`（主键
  `(role_id,template_id)`，双任务列表）与 `home_cirrus`（每角色 8 行，is_win/timestamp/
  ger_id/cost_type）；`EnsureHomeTasks` 懒种子，`Load/SaveHomeTasks`/`Load/SaveHomeCirrus`
  并入 `SaveRole` 事务。
- 断言：`vertical_slice` **390 ×2**（+9 条 M33，fresh role `account+"hm33"`）、
  `persistence_check` **241**（phase 63 三条，`SCHEMA_VERSION=51`：家园任务/点/魔藤
  跨 SIGKILL + 重启领奖再 kill + v50→v51 迁移；v36/v37/v38 fixture 同步清理新表/列）、
  build / `--self-test` / ctest 1/1 全绿。规格 `M33_HOME_TASK_CIRRUS.md`；未跑 arm64
  原 UI（任务大厅/悬赏/魔藤生产/积分兑换待 B7）。B8 剩余 187 条协议桩覆盖只登记、
  本模块未实施；下一步按 P0：**114 成就**。

**上一轮（2026-12-20）**：**110 联系GM（`PM_FeedBackInterface`，schema v50）已实现并通过协议级 + 持久化断言**：
- 命令：`cs_role_suggest_open 0x2794→0x2795 {u8 open}`（固定 1）、`cs_role_suggest
  0x2796 {string title, string content}→0x2797 {u8 status}`（0 受理 / 1 拒绝）；两对均
  相邻 +1（`--self-test` 补 2 条映射断言）；无推送。
- 规则：无角色、请求体缺串/截断、标题或正文为空 → 1；同一角色 600 秒内再次提交 → 1；
  受理时以当前 unix 秒写入 `feedback(role_id,title,content,created_at)` 并回 0，
  `sc_role_suggest_open` 让 `PM_FeedBackInterface::allowShow()` 显示 110 入口。
- schema v49→v50：新增 `feedback` 表及 `(role_id, created_at)` 索引；v36/v37/v38
  迁移 fixture 均 `DROP TABLE feedback` 后验证可重建。
- 断言：`vertical_slice` **381 ×2**（+3 条 110）、`persistence_check` **238**
  （phase 62 三条；`SCHEMA_VERSION=50`，SIGKILL 验证反馈行/开关/冷却与回拨后二次提交）、
  build / `--self-test` / ctest 1/1 全绿。未跑 arm64 原 UI（`M32_FEEDBACK.md`）；下一步
  按 P0：**804/716/713 home 剩余 7** → **114 成就**。

**上一轮（2026-12-20）**：**404 膜拜钻石兽（`TK_LayerUnionOrz` / `TK_UnionManager`，schema v49）已实现并通过协议级 + 持久化断言**：
- 命令：`cs_family_worship 0x343A→0x343B`（`u8 type` → `u8 type, u8 result[, u32 taskId]`）、
  `cs_family_worship_fight 0x343C→0x343D`（成功 `status 1/2 + u16 + sc_fight structDatas + u32 reward`）、
  `cs_family_worship_info 0x343E→0x343F`（`u8,u8,u32`）、`cs_family_worship_limit
  0x3443→0x3444`（`u8,u8,u16`）；推送 `0x3440` 个人次数、`0x3441` 战斗奖励、`0x3442`
  公会次数+奖池、`0x4E8C` 任务变化；`ResponseCommandFor` 4 条 + `--self-test` 4 条。
- 规则：`type 1` 膜拜（个人每日 3 / 公会每日 10，按 `xml/task` type 6 顺序选第一个今日未领
  且满足条件的任务，公会奖池 +5 钻；`type 2` 刷新耗 1000 金币）；条件 `800/801/802/803`
  全部判定与领取消耗（801 精灵、802 0 阶 Type 50..55 装备）；`64001` 对 7020 钻石兽跑
  `ResolveBattle`，战斗只把奖励写入 `role.worship_fight_reward`，领取 `cs_task_operate`
  时按 `max(1, damage/100)` clamp 奖池发钻石并扣池；type-6 的 `cs_task_get_info` 只发当前
  激活一行。`xml/functions` 404 的 `level` 是 1（405/406/407 才是 30 级，旧“公会 30 级
  门槛”注记作废）。
- schema v48→v49：`role` 新增 `worship_task_id / worship_seq / worship_task_fought /
  worship_fight_reward`，`guild` 新增 `worship_day / worship_times / worship_reward`；
  v36/v37/v38 迁移 fixture 均 DROP 7 列后验证升 v49，旧角色/旧公会默认 0。
- 断言：`vertical_slice` **378 ×2**（新增 10 条 404 步骤，完整走 17 个任务）、
  `persistence_check` **235**（phase 61 三条；`SCHEMA_VERSION=49`）、build / `--self-test` /
  ctest 1/1 全绿。未跑 arm64 原 UI（`M31_WORSHIP.md`）；下一步按 P0：**110 联系GM** →
  **804/716/713 home 剩余 7** → **114 成就**。

**上一轮（2026-12-20）**：**103 合成炉（`PM_ComposeInterface` / `PM_ComposeMgr`，schema 仍 v48）已实现并通过协议级 + 持久化断言**：
- 命令：9 条均相邻 +1（`--self-test` 9 条映射）：`cs_combine_do 0x3391→0x3392`（应答
  `u8 code` 0 成功；结果走带外推送 `0x3393 sc_combine_ger` / `0x3394 sc_combine_equip`）、
  `cs_combine_info 0x3397→0x3398`（空列表）、`cs_combine_mega_info 0x3399→0x339A`（20 行
  mega 表）、`cs_combine_do_mega 0x339C→0x339D`、`cs_combine_decompose_birds
  0x339E→0x339F`（47150→22057 / 38060→22058）、`cs_combine_evolution 0x33A0→0x33A1`
  （只列 38060）、`cs_ger_mirror_info 0x28EF→0x28F0`、`cs_ger_mirror_convert
  0x28F1→0x28F2`、`cs_ger_mirror_commit 0x28F3→0x28F4`。
- `cs_combine_do` kind：1 模板配方（`xml/item/combine` 115 行，type1 精灵/type2 物品）；
  2/3 有配方按配方、否则随机类别；4 批量随机（5 个一组，类别 2/3/4/5/6/7 按客户端
  item 池、类别 1 按精灵池）；5 升星石（三件同族，10M/50M）；6 训练师 Z 装备
  （`zequip_trainer_compose` 96 行，`param2=aim_id`）；7 阵型装备升级（`uids[0]` 反查
  recipe）；8 超精灵合成（`alphager_compose` 8 行）；9 远古涅槃（4×47150 等级 0/100/
  200/300 + 100×22056 → 38060）。失败码 1 BadRequest/2 NoCoin/3 NoDiamond/4 BadTarget/
  5 NoGer/6 Unsupported/7 ItemShort。镜像 500/1000/2000 钻石，pending 仅进程内；
  `SaveGers` UPDATE 补写 `type_id`。
- 断言：`vertical_slice` **368 ×2**（新增 18 条 c103 步骤）、`persistence_check`
  **232**（phase 60 三条，schema 仍 v48）、build / `--self-test` / ctest 1/1 全绿。
- 未跑 arm64 原 UI（`M30_COMBINE.md`）；下一步按 P0：**404 膜拜钻石兽** → **110 联系GM**
  → **804/716/713 home 剩余 7** → **114 成就**。

**上一轮（2026-12-20）**：**115 分解炉（`ItemManager` 五条命令）已实现并通过协议级 + 持久化断言（schema 仍 v48）**：
- 命令：`cs_item_decompose 0x2994 -> 0x2995`（请求 `{u16 n, n×{u8 kind, u64 uid}}`；
  kind 1 精灵/2 装备/3 符文/4 训练师装备/5 特性书，炉内 1..4 合计上限 10；成功
  `{u8 1, u64 decomposeID, u16 n, n×{u8 type,u32 value}}`，type 3 徽章 / type 6
  `item<<16|count`）、`cs_item_decompose_again 0x2999 {u64 id} -> 0x299A`
  （耗 1 还原药剂 `20036` 替换奖励，缺药 `u8 5`）、`cs_item_decompose_by_money
  0x2997 -> 0x2998`（扣 30 钻石替换奖励，不耗药）、`cs_item_decompose_by_money_cost
  0x299B -> 0x299C`（30）、`cs_item_decompose_again_cost 0x299D -> 0x299E`
  （1×20036）。五组均相邻 +1，`--self-test` 补 5 条映射。
- 模型：`Catalog` 解析 `xml/item/equip_decompose`（四类星级经验）、
  `xml/item/equip_dec_grade`（0/10/100/1000/5000）与 `xml/decompose_book`
  （158 行特性书 → `20132 修行积分 ×800|15000`）；奖励按经验缩放（徽章
  `total*0.25*grade_scale`、奥义结晶 `total*0.04*grade_scale`、果实/月球石/
  分档矿石/独占 `34100`，特性书固定），`resolve_coin` 仍走 `Role::resolve_coin`
  与 0x27D8 推送（不写背包 20037）。`PendingDecompose` 只存进程内，重启失效；
  输入/钱包/背包由现有 `SaveRole` 落库，故 schema 不变（仍 v48）；
  `CanReplaceDecomposeRewards` 防重 roll 套利。
- 可达性：`PM_LayerHomelandCompose::sendResolve`、`PM_LayerResolveMain` 与
  `TK_LayerRewardMore::onResolveAgainClicked` 原链路存在；本轮**未跑 arm64 原 UI
  验收**，按 B7 规则保留待验（`M29_DECOMPOSE.md`）。
- 断言：`vertical_slice` **350 ×2**、`persistence_check` **229**（phase 59 四条；
  `SCHEMA_VERSION=48` 不变）、build / `--self-test` / ctest 1/1 全绿。
- 终态：设备服 12381 未触碰（pid 88274，db md5 `b8987fbb482fe3db16c6db3c5a2f4202`，
  role1 `1|vsh11106|1|0|1|48236974|12780`，schema v44）；
  `build/libgame_fix28.so` md5 `91bfbc53519fe128f5caaf21659719cc` 未变。
下一步仍按 `/tmp/pkq_inventory.md` §2 P0 顺序：**404 膜拜钻石兽**（`0x343a/0x343c/0x343e/0x3443`，
`xml/functions` level=1，不是 30 级门槛；本轮已完成）→ **110 联系GM**（`0x2796/0x2794`）
→ **804/716/713 home 剩余 7** → **114 成就**。

**上一轮（2026-12-20）**：**109 商店补齐（`TK_ShopManager` + `PM_ChargeInterface`，schema v48）已实现并通过协议级 + 持久化断言**：
- 命令：补全 8 条 STUB：`cs_shop_encounter 0x29D6 -> 0x29D7`（2 个合成商店 6666/50000，
  `u16 shopId,u32 refreshSec,u16 goodsCount+ids`，末尾 `u32` 公会货币刷新门槛 50）、
  `cs_shop_refresh 0x29E0 {u16 shopId} -> 0x29E1`（6666 扣 50 钻 / 50000 扣 50 公会货币，
  成功回一行并刷新 6h）、`cs_shop_seed 0x29E7 -> 0x29E8`（6676 的 5 行种子）、
  `cs_shop_set_pay_type 0x29EC -> 0x29ED`（消费 `[u32,u32,vector<u32>]` 回空体）、
  `cs_shop_family_limit_info 0x29E2 -> 0x29E3`（4 档 `PM_UnionShopInfo` + RewardData）、
  `cs_shop_family_lilmit_buy 0x29E4 -> 0x29E5`（`u8 shopId` -> `u8 status`）、
  `cs_role_newLimit_all 0x2657 -> 0x2658`（空列表）、`cs_activity_get_payExt_info
  0x2EBC -> 0x2793`（**非 +1**，`ResponseCommandFor` 显式映射 + `--self-test` 1 条）。
- 模型：`xml/shop/goods` 未归属表商店的 874 行按 `MoneyType` 归入合成商店：
  MT2+MT3 37 行 → 神秘商店 6666（0x1a0a），MT6 725 行 → 公会商店 50000；
  `Catalog::ShopGoodsOfShop` 按 goods-id 输出，`OnShopBuy` 支持 6666/50000 及
  `MoneyType 3 徽章 / 6 公会货币 / 9 奥义结晶 / 10 荣誉 / 13 飞行石 / 14 修行积分`。
  `Role` 新增五个商店钱包 + `shop_refresh / shop_limit_use` 表（v47→v48，
  旧角色默认 0 空）；`sc_role_info` 字段 43/45/46/54/58 回填，对应五条 pre-push
  `0x2778/0x27D8/0x27CB/0x27B4/0x27C0`。
- 可达性：`TK_ShopManager`/`PM_ChargeInterface` 原面板链路存在（`PM_UnionShop`、
  `TK_ShopMystery`、`PM_LayerHomeLandChooseSeed`、`TK_ShopMain::go2Page`）；本轮
  **未跑 arm64 原 UI 验收**，按协议级 + 持久化断言覆盖（规格 `M28_SHOP_FULL.md`）。
- 断言：`vertical_slice` **343 ×2**（＋11 steps）、`persistence_check` **225 PASS**
  （`SCHEMA_VERSION=48`，phase 58 两条；v36/v37 迁移 fixture 与 v38→v48 迁移断言含新列新表）；
  `--self-test` 与 ctest 1/1。
- 终态：设备服 12381 未触碰（pid 88274，db md5 `b8987fbb482fe3db16c6db3c5a2f4202`，
  role1 `1|vsh11106|1|0|1|48236974|12780`，schema v44）；
  `build/libgame_fix28.so` md5 `91bfbc53519fe128f5caaf21659719cc` 未变。
下一步：按 `/tmp/pkq_inventory.md` §2 P0 顺序：**115 分解炉**（5 条）→ **103 合成炉**（8 条）
→ 404 膜拜钻石兽 → 110 联系GM → 804/716/713 home 剩余 7 → 114 成就（UI/验收）。

**上一轮（2026-12-20）**：**旧签到 113（`PM_DailyRewardDataManager`，schema v47）已实现并通过协议级 + 持久化断言**：
- 命令：`cs_sign_reward_info 0x50DD -> 0x50DE`（空体；`u8 status`，1 时两段
  `u16 count + count×{u8 signCount, u16 n, n×p_rewardValue, u8 isGet}`（月签列表/累计
  箱列表），再 `u8 sumSignCount + u8 isGetSignReward`）；`cs_sign_reward 0x50E0
  {u8 type, u8 signCount} -> 0x50E1`（成功 `u8 1 + u8 type + u8 signCount + u16 n +
  n×p_rewardValue`，拒绝 3 字节 `2,type,signCount`）；`ResponseCommandFor` 2 条 +
  `--self-test` 2 条。
- 模型：月签按 `xml/sign` 严格顺序签（`signCount == legacy_sign_days + 1`，
  `last_day` 记本地 YYYYMMDD，一天一次）；累计档位 `[5,10,15,20,25]`（当月≥30 天
  再加 30），`signCount <= signed_days` 且未领才可领；新表
  `legacy_sign(role_id,month,signed_days,last_day)` 与 `legacy_sign_sum(role_id,
  month,threshold)` v46→v47，旧角色空；与 818 新签到表/状态互不影响（规格
  `M15_LEGACY_SIGN.md`）。
- 可达性：`PM_DailyInterface` 113 / 0x71 → `createFunctionDialog` →
  `PM_DailyRewardMainLayer` 有 create 链；本轮**未跑 arm64 原 UI 验收**，按协议级 +
  持久化断言覆盖，不做 Frida 伪造。
- 断言：`vertical_slice` **332 ×2**（旧签到新增 1 个 step）、`persistence_check`
  **223 PASS**（`SCHEMA_VERSION=47`，phase 57；v38→v47 迁移测试额外 DROP 并断言
  两新表重建为空）；`--self-test` 与 ctest 1/1。
- 终态：设备服 12381 未触碰（pid 88274，db md5 `b8987fbb482fe3db16c6db3c5a2f4202`，
  role1 `1|vsh11106|1|0|1|48236974|12780`，schema v44）；
  `build/libgame_fix28.so` md5 `91bfbc53519fe128f5caaf21659719cc` 未变。
下一步：**Track 3 — 109 商店补齐**（`TK_ShopManager` 剩余 STUB）→ 其余 P0 见
`NEXT_STEP.md` 最新节；113 原 UI 待 arm64 真机验收。

**上一轮（2026-12-20）**：**M27 切片 8 传奇扭蛋 / 点券商城（schema v46）已实现并通过协议级 + 持久化断言**：
- 命令：`cs_box_ticket_info 0x2F00 -> 0x2F01`（`u16 280, u16 2800`）、
  `cs_box_ticket_shop 0x2EFE {u8 mode} -> 0x2EFF`（`u8 status`；1 时
  `u16 count + count×{u8 7, u32 type_id<<16|1}`，mode 1 单抽 / 2 十连，其余或余额
  不足回 `u8 2`）；成功前 pre-push `sc_role_update_ticket 0x27B3 {u32 ticket}` +
  `0x28EA` 新精灵；`ResponseCommandFor` 显式 2 条 + `--self-test` 2 条。
- 模型：客户端无点券价目/奖励表，只有 `xml/item/showGer` 的 33 个去重精灵 id
  （catalog 解析）；单抽 280 / 十连 2800 点券、均匀抽池为服务端自建模型；
  `role.ticket` 新列 v45→v46（旧角色默认 0，`sc_role_info` 字段 53 回填）；
  确定性 `mt19937_64` seed（role/day/ticket-before/mode），每次抽一只入 `ger`。
  `protocol.yaml` 把 0x2EFE 请求参数改为 `unsigned char`（反编译 `WriteUINT8`）。
- 可达性：`PM_TicketInterface` 绑定 802/0x322、`PM_LayerTicketMain`/`PM_NodeNewEgg`
  有正常 create 链；本轮**未跑 arm64 原 UI 验收**，按协议级 + 持久化断言覆盖，不做
  Frida 伪造（规格 `M27_GACHA.md` §8）。
- 断言：`vertical_slice` **331 ×2**（M27 slice 8 新增 1 个 step）、
  `persistence_check` **220 PASS**（`SCHEMA_VERSION=46`，phase 56；v36/v37/v38 迁移
  补齐 `ticket` 列迁移断言）；`--self-test` 与 ctest 1/1。
- 终态：设备服 12381 未触碰（pid 88274，db md5 `b8987fbb482fe3db16c6db3c5a2f4202`，
  role1 `1|vsh11106|1|0|1|48236974|12780`，schema v44）；
  `build/libgame_fix28.so` md5 `91bfbc53519fe128f5caaf21659719cc` 未变。
下一步：**Track 3 — 109 商店补齐**（TK_ShopManager 剩余 7 STUB）→ 其余 P0 见
`NEXT_STEP.md` 最新节。

**上一轮（2026-12-20）**：**M15 新签到切片 4（老虎机 / 抽奖池 / 筹码兑换，schema v45）已实现并通过协议级 + 持久化断言**：
- 命令：`cs_dSign_draw 0x4212 -> 0x4213`（每日 1 次奖池抽，`u8 status` + 成功
  `u8 rewardIndex + u16 poolLv + u16 1 + p_rewardValue + u16 leftDraw +
  u16 poolLvUpLeft`）、`cs_dSign_laohuji 0x4214 -> 0x4215`（`{u32 bet}`，
  3×u8 图案 1..7 + `u32 ratio×100` + `u32 payout`，三连同号赔 `bet*symbol`）、
  `cs_dSign_convert_chip 0x4216 -> 0x4217`（`{u8 type,u32 amount}`，
  type1 钻→筹码按 dtoc、type2 筹码→钻按 ctod，`chipDelta` 负数补码 +
  `u8 reserved + u32 diamondDelta`）；`ResponseCommandFor` 显式 3 条 +
  `--self-test` 3 条。
- 表：`xml/sign_lottery` 解析 6 级奖池与 min/max/ctod/dtoc；`dsign_lottery`
  新表 v44→v45（`chips/pool_lv/pool_draws/draw_day/pool_left`），
  `OnDSignInfo` 回填 `LeftDrawCount/PoolLv/PoolLvUpLeftTimes/ChipNum`，
  签到/补签应答回真实 `role->dsign_chips`。
- 可达性：`PM_LayerDailyRewardPool` 在 shipped client 无 `create()` 调用者（死 UI），
  0x4212 只做协议级断言；不做 Frida 伪造；老虎机/兑换本轮未跑 arm64 原 UI。
- 断言：`vertical_slice` **330 ×2**（M15 步骤 21d 新增 7 条）；
  `persistence_check` **218 PASS**（`SCHEMA_VERSION=45`，phase 55 校验
  `dsign_lottery` 行、100 钻→10 筹码、投注结算、2 筹码→18 钻、SIGKILL 保持，
  v38→v45 迁移含 `dsign_lottery`）；`--self-test` 与 ctest 1/1。
- 终态：设备服 12381 未触碰（pid 88274，db md5 `b8987fbb482fe3db16c6db3c5a2f4202`，
  role1 `1|vsh11106|1|0|1|48236974|12780`，schema v44）；
  `build/libgame_fix28.so` md5 `91bfbc53519fe128f5caaf21659719cc` 未变。
下一步：**P3c `airport_nature` 全 0 属性**（按表值全 0 只做解析/显示口径，不发明战斗
公式，无需 arm64）→ **非付费低等级面板可达性盘点**（102/802/115/103/105/106/
201/725/202/114/113/851/403/837）→ 低成本实现顺序见 `NEXT_STEP.md` 最新节。

**上一轮（2026-12-20）**：**P3a M27 legacy 旧版扭蛋 4 命令已实现并通过协议级 + 持久化断言（schema 仍 v44）**：
- 命令：`cs_box_shop_view 0x2ef6 -> 0x2ef7`（`u8 status` + 1 时 `u16 count + rows`）、
  `cs_box_shop_refresh 0x2ef8 -> 0x2ef9`（同 rows + `u32 refreshTime=LocalDayEnd`）、
  `cs_box_shop_get 0x2efa -> 0x2efb`（仅 status，按当前 offer 扣货币/钻石发奖）、
  `cs_box_free_get 0x2efc -> 0x2efd`（仅 status，用钻石免费 keys 9/11/13，用尽回 2）；
  `ResponseCommandFor` 显式 4 条 + `--self-test` 4 条断言。
- 模型：boxId 经 `BoxLayerOf`（24001/24002/24003/24100）；mode 0 物品单抽 / 1 钻石单抽 /
  2 钻石十连 / 3-4 物品十连（slot 0 归一）；offer 计数复用 `role_daily` keys 17..25
  （`17+layer*3+slot`），确定性 seed（role/day/canonicalId/slot/counter）复用
  `MakeBoxReward`，view/refresh 与 get/free_get 发奖一致；pre-push 同 `OnBoxShop`。
- 可达性：老 `PM_LayerCardBoxShop::create`(0x13e1a78) 与 `PM_LayerCallShopNewMain::create`
  (0x13c65b0) 无调用者，主城扭蛋走 `PM_LayerNewEgg`，原 UI 死代码不可达；按约束不删节点、
  不做 Frida 伪造，证据与模型写入 `M27_GACHA.md` §7。
- 断言：`vertical_slice` **323 ×2**（M27 第 32 节新增 6 条）；`persistence_check`
  **213 PASS**（`SCHEMA_VERSION=44` 不变；phase 54 校验 keys 17/21/11=2/1/1、
  SIGKILL 后 view2/背包/ger 保持、再次 free_get(2)=2）；`--self-test` 与 ctest 1/1。
- 终态：设备服 12381 未触碰（pid 88274，db md5 `b8987fbb482fe3db16c6db3c5a2f4202`，
  role1 `1|vsh11106|1|0|1|48236974|12780`，schema v44）；
  `build/libgame_fix28.so` md5 `91bfbc53519fe128f5caaf21659719cc` 未变。
**更早（2026-12-20）**：**M23 切片 5 龙穴飞行/暂停/聊天已实现并通过 arm64 原 UI 验收（schema 仍 v44）**：
- 命令：`cs_carlos_relic_mov 0x3a14 {u32 targID} -> 0x3a15 u8 status`（0 成功/2 不可前往；
  `travel=max(2,ceil(hypot/speed))`）、`cs_carlos_relic_mov_stop 0x3a16 -> 0x3a17` 空回包 +
  0x3a2f 推送、`cs_carlos_relic_talk 0x3a2b {u16 len+bytes} -> 0x3a2e 单行 PM_Carlos_Talk`、
  `cs_carlos_relic_get_talk 0x3a2c -> 0x3a2d u16 n + 行`；`ResponseCommandFor` 显式
  `0x3a14→0x3a15`/`0x3a16→0x3a17`/`0x3a2b→0x3a2e`/`0x3a2c→0x3a2d`，`--self-test` 4 条。
- 状态：0x3a12/0x3a13/0x3a2f 复用 `PM_Carlos_Player` 行；岛屿坐标服务端统一给
  （1=(160,700)、2=(420,850)、3=(540,860)、4=(120,520)、5=(480,600)、6 大 boss=(320,1020)，
  出生点 (300,420)，全部 ×10 上线）；`DragonWarEnd` 把战场结束时间改成滚动 2400 秒
  （客户端 onGoClick/timeTick 用 `endTime-serverTime < 0x961` 判活）；0x3a12 进图在
  `sign==0` 时自动置 1 并 `SaveRole`（显式 0x3a21 仍清 0）；飞机位置/聊天只放会话内存。
- 空回包崩溃修复：0x3a29 必须回 `u32 targID + 25B island part + u16 0`（31B，否则
  `PM_Dragon_island::updatePart+28` SIGSEGV）；0x3a25 必须回 `u16 0 + u8 0 + u16 0`（5B，
  否则 `PM_LayerDragonPlayerReport::setGerArrayAddReport+816` SIGSEGV）。
- 断言：`vertical_slice` **317 ×2**（28j'' 改角色/岛屿详情解析，新增 move/arrive/广播/
  窗口/坐标/聊天断言）；`persistence_check` **212**（`SCHEMA_VERSION=44` 不变，phase 39/40
  + 53 全绿）；`--self-test` 与 ctest 1/1。
- arm64 原 UI（无 Frida 伪造/删节点）：龙穴 tab `(111,369)` → `进入战场 (540,1958)` 日志
  `dragon enter auto-sign role=1` + `pre-push 0x3a12 out=253B`；双击岛5 `(810,1195)` →
  `dragon move target=5 travel=5`/`0x3a14 out=1B`/`push 0x3a2f out=101B`，到达
  `0x3a29 out=31B` 打开快龙战斗层 `100000/100000` 无 SIGSEGV；返回 `(990,250)` 后重飞，
  点飞机弹出 `查看/暂停`，点暂停 → `dragon move stop role=1 at=(382,808)` /
  `0x3a16 in=0B -> out=0B`，飞机停在原地且不触发到达；聊天 `(1045,1899)`→输入
  `(321,2085)` 输入 `hello`+`keyevent 66`→发送 `(931,2093)` → `dragon talk len=5 rows=1`/
  `0x3a2b in=7B -> out=22B`，列表显示消息；全程无 `Fatal signal/SIGSEGV`。
- 截图 `artifacts/m23_dragon_map_20261220.png`、`m23_dragon_island_detail_20261220.png`、
  `m23_dragon_stop_popup_20261220.png`、`m23_dragon_stopped_20261220.png`、
  `m23_dragon_chat_sent_20261220.png`；坐标入 `tools/coords.json`（`dragon_map`/`dragon_chat`）。
- 终态：停 12381 清 WAL 从 `/tmp/pkq_p2_pre_ui.db` 恢复（md5
  `b8987fbb482fe3db16c6db3c5a2f4202`）并重启，pid **88274**，schema v44；role1
  `level=1/exp=0/role_rank=1/gold=48236974/diamond=12780`；`build/libgame_fix28.so` md5
  `91bfbc53519fe128f5caaf21659719cc` 未变；`dragon_island` 空。


**更早（2026-12-20）**：**M16 切片 6 成长主线任务（`PM_SevenGrowManager` 0x4011/0x4013 + `xml/maintasks`）已实现并通过 arm64 原 UI 验收（schema v44）**：
- 命令链（反编译确认）：`cs_maintask_info 0x4011`（空体，`TK_SceneLoading::initDataOnFrame`
  每次进场景发）→ `sc_maintask_info 0x4012` = `{u32 taskID, u64 finish, u8 state}`
  （管理器先清数组再只插 1 行；state 0=进行中/1=可领取）；`cs_maintask_draw 0x4013
  {u32 taskID}` → `sc_maintask_draw 0x4014` = `{u8 status[, status==1 时 u16 n +
  n×p_rewardValue]}`，status 1 成功/2 任务不存在/3 已领取/4 未完成/5 未开启；
  `ResponseCommandFor` 显式映射 `0x4011→0x4012`/`0x4013→0x4014`，`--self-test` 2 条。
  与教程 `0x4015/0x4017` 的 `role_flag` kind2 位图链无关；`xml/growtask` 371 行属于
  7 天 `cs_payGuide_seven_*` 链，未接。
- 表/模型：`catalog` 按块解析 `xml/maintasks` 331 行（id 1001..1331；文件尾杂散 `0xef`
  字节，不能严格 XML parser）；`<reward type="2" typeid num/>` → `RewardEntry{1,
  typeid, num}`。按 `desc` 前缀评估：等级/转生/普通关 page1 `number=N`/转生后关 page4
  `number=100+N`/上阵只数（MVP 只上阵 1 只，故 1004 停 1/2）/首只精灵等级/战斗力
  `FightPowerOf`；`funtype==804` 的 8 行家园建筑按 `funtype1/10` 经
  `kHomeBuildLocalType` 映射 `homeland_builds[1..8]`；精灵+N 进化/一转二转/装备强化
  与精炼暂无法观测，诚实报 0。
- 顺序模型：当前任务 = 第一个未领行；领取成功 `GrantRewards` 发奖 + `SaveRole`，并推
  一帧 `0x4012`（下一行），否则面板在领取动画后重画刚领掉的行。新表
  `maintask_claim(role_id, task_id)` schema v43→v44，`LoadMaintaskClaims`/
  `SaveMaintaskClaims`（`SaveRole` 同事务）。
- 断言：`vertical_slice` 新增 1 条（312 ×2：info 1001 1/1、逐领 1001/1002/1003 校验
  3 奖励 18B/下一行 push/钱袋 +5,500,000 coin 与 20072/20073 各 +1650、refuse 2/3/4/5
  各 1B）；`persistence_check` `SCHEMA_VERSION=44`，phase 53（claim 落库/SIGKILL 后
  1004 1/2/重领 1001 status 3）+ v38→v44 迁移断言（含 `maintask_claim` 0 行），总 **212**。
- arm64 原 UI 验收（无 Frida 伪造/删节点）：临时把 role1 等级置 5，主城 `任务
  (829,466)` 打开原面板默认 `主线任务` 页，`0x4011 in=0B -> out=13B`，卡片显示
  「训练师等级达到2级 / 进度 1/1 / 完成 / 500.00千 / 600 / 600」；点 `领取奖励
  (541,1750)` → `0x4013 in=4B -> out=18B` + `push 0x4012 out=13B`，顶栏金币
  48.23→48.73百万、飘 `获得金币*500000/木材*600/石头*600`，卡片当场切 1002
  （4.00百万/400/400）；再领 1002、1003 顶栏 53.73百万，卡片切 1004「上阵2只精灵
  1/2」且按钮变 `前往`；DB `maintask_claim=[1001,1002,1003]`，无 SIGSEGV。截图
  `artifacts/m16_maintask_before_20261220.png`、`m16_maintask_claimed_1001_20261220.png`、
  `m16_maintask_claimed_1002_20261220.png`、`m16_maintask_next_1004_20261220.png`；
  坐标 `task_panel.tab_main [298,527]`、`claim_or_go [541,1750]` 入 `tools/coords.json`。
- 终态：停 12381 清 WAL 从 `/tmp/pkq_p1_pre_ui.db` 恢复并重启
  （`[db] schema at version 44 (was 43)`），pid **45729**；role1 `level=1/role_rank=1/
  gold=48236974/diamond=12780`，`maintask_claim` 0 行，`build/libgame_fix28.so` md5 未变。


**更早（2026-12-20）**：**ARM64 清单 B4 尾 3 技能冷却持久化 / 战场剩余命令 / Type-105 拆行已实现并通过 arm64 原 UI 验收（schema v43）**：
- 技能冷却：`KarosState::plane_skill_cd` 按 `skill_id` 存 unix 秒截止，schema **v42→v43**
  新增 `plane_skill_cd(role_id, skill_id, use_time)`；`KarosSkillRows` 清理过期项并标 dirty，
  `OnKarosUsePlaneSkill` 成功后 `SaveRole`，`PushKarosSelf`/`OnKarosSelf` 读写真实冷却；
  `persistence_check` phase 51d 断言 SIGKILL 重启后 `0x39e5` 仍带 use_time 且再次请求 status 4；
  真机停服重启后读回冷却、冷却期内客户端不发 `0x3a08`，到期后再点 `(994,1786)` 发
  `status=0 useTime=1797698010`。
- B4 尾巴 3 七命令：`0x39ed/0x39ee`（4×u16 0）、`0x39ef/0x39f0`（status 2）、
  `0x39f6/0x39fb`（聊天；请求是 `SerBuffer::Write` 的 u16 长度前缀；内存 ring 50 行、
  回显+广播；`ResponseCommandFor` 显式映射）、`0x39f7/0x39f8`、`0x39f9/0x39fa`（前 20 +
  自己）、`0x39fd/0x39fe`（报名 1/否则 0）、`0x3a04/0x3a05`（本季末）；`--self-test` 7 条；
  `vertical_slice` 新增 B4 tail 3 断言段。
- Type-105 拆行：`WriteItemBag` 对 Type-105 按份输出 1-count 行（uid 0 号==item_id，其余
  `0x100000000|item_id<<16|i`，上限 500 行），`ResolvePlaneItemUid` 还原 itemID；
  `PushItems`/`PushItemCounts` 遇 Type-105 降级为 `PushBagRefresh`（`0x2984` 全量刷新）；
  合成成功 `pre_push` 一帧 `0x2984`、不再发 `0x2976`。原 `PM_LayerPlaneEquipList` 面板
  `闲置数量:5 / 最大消耗:500.00千`，批量合成 `(962,2149)` 发 `0x5b0d in=9B -> out=1B`
  （`mode=1 groups=1 cost=500000 status=0`）、单帧 `0x2984 out=1754B`，DB `23302=1`。
- 断言基线：build / `--self-test` / ctest 1/1 / `vertical_slice` **311 ×2**（两个 fresh DB）/
  `persistence_check` **210**。arm64 原 UI 验收（无 Frida 伪造/删节点）：卡洛斯签到
  `(354,362)` → 进战场 `(540,1950)` → 聊天 `(1045,1899)` → 输入框 `(440,2093)` 输入
  `tail3hi` → `keyevent 66` 提交 → 发送 `(931,2093)`：`karos talk role=1 len=7 rows=1`、
  `0x39f6 in=9B -> out=24B`，行显示 `vsh11106：*ai*3hi`；战绩 `(295,352)` →
  `0x39f9 out=29B`，表格 `vsh11106 [1区-1] 40 0 0 1143`；飞机 `(202,1331)`→查看
  `(88,1330)` → `0x39ed in=8B -> out=8B` 打开 `PM_LayerKarosPlayerReport`。`0x39ef` 仅
  `TK_SceneGame::rePlay` 调用、`0x39fd` 按钮在 `rebornSec=0` 常活隐藏，协议断言覆盖并记明。
  截图 `artifacts/b4tail3_*_20261219.png`（拆行/批量）与 `b4tail3_*_20261220.png`（签到/
  聊天/战绩/载具详情），坐标入 `tools/coords.json`。验收后停 12381 清 WAL 并从
  `/tmp/pkq_b4tail3_before.db` 恢复，重启迁移 v41→v43；终态 role1 `level=1/exp=0/role_rank=1/
  gold=48236974/diamond=12780/energy=180`、`karos.plane_level=2/special_display_type=0`、
  `plane_equip`/`plane_skill_cd` 0 行、Type-105 仅 23101/23102/23106 各 1；12381 当前 pid 21707，
  `build/libgame_fix28.so` md5 未变 `91bfbc53519fe128f5caaf21659719cc`。
下一步：B4 尾 3 已完成；仅 `airport_nature` 表数值全 0 未参与属性计算（不阻塞）。

**上一轮（2026-12-19）**：**ARM64 清单 B4 尾 2 飞机装配/改装已实现并通过 arm64 原 UI 验收（schema v42）**：
`0x5B05 cs_plane_equip → 0x5B06`（请求 `{u16 planeID,u16 slot,u64 itemUID,u16 oldPlaneID}`，
成功 `u8 0 + u16 planeID + u16 slot + u64 itemUID` 13B）、`0x5B07 cs_plane_down_equip →
0x5B08 {u8 status}`（+ 成功 13B）、`0x5B0B cs_plane_equip_info → 0x5B0C`（`u16 n +
n×{u16 planeID,u16 slots, slots×{u8 slot,u8 state,u64 itemUID}}`，50 模板×4 槽 2202B）、
`0x5B0D cs_plane_equip_compose_batch → 0x5B0E {u8 status}`（0 成功/2 金币不足/3 非法/
4 数量不足；mode 0 单合/mode 1 按 Star/SubStar 批量）。解析 `xml/airport_nature` 55 行、
`plane_equip_sign` 50 行（6..55）、`plane_equip_combine` 24 行；新增
`KarosState::plane_equip` 与 schema **v41→v42** 表 `plane_equip(role_id,plane_id,slot,
item_id)`（PK role_id,plane_id,slot），`LoadKaros`/`SaveKaros` 读写。**槽位只对 6..55
模板下发/接受**：`PM_NodePlaneEquipUnit::setData` 对已装备槽查 `plane_equip_sign` 的
`plane_icon` 并直接传给 `createSpriteFrame`，1..5 无表行会空指针 SIGSEGV（真机在 plane 2
复现后修复）。测试：`vertical_slice` B4 tail 2（50 模板 info、equip/move/幂等/坏槽/坏道具/
plane 2 拒绝/装备不可合成/down/mode0 合成/mode1 双组/重复合成/重连/贫穷 status 2）→
**310 ×2**（两个 fresh DB），`persistence_check` phase 51c + v38→v42 迁移 → **209**，
build / `--self-test` / ctest 1/1 全绿。真机原 `PM_LayerUnionPlaneSign`（临时 seed
`plane_level=6`）点左上槽 `(190,1610)` 开原 `PM_LayerPlaneEquipList` → 选 23201 点
装备 `(962,2006)` 收 `0x5b05 in=14B -> out=13B` + `pre-push 0x5b0c`，槽位绘出道具图标
（`artifacts/b4tail2_equipped_20261219.png`）→ 重开点卸下 `(962,2006)` 收 `0x5b07 in=4B
-> out=13B` 槽位清空 → 选 23202 点单合 `(523,2149)` 收 `0x5b0d in=9B -> out=1B`（金币
-500,000、23202×5→23302×1），截图 `artifacts/b4tail2_*_20261219.png`。MVP 同 itemID
堆为单个 ItemData，原 UI“闲置数量/最大消耗”按行数显示 1/0，故“批量合成”按钮不发包
（mode 1 由协议断言覆盖）。验收后停 12381 清 WAL 并从 `/tmp/pkq_planetest_before.db`
恢复设备库，重启迁移到 v42；终态 role1 `level=1/exp=0/role_rank=1/gold=48236974/
diamond=12780/energy=180/coin_buy_times=2`、`karos.plane_level=2/
special_display_type=0`、`plane_equip` 0 行、无临时 Type105 道具；12381 当前 pid 97871，
`build/libgame_fix28.so` md5 未变 `91bfbc53519fe128f5caaf21659719cc`。
下一步：B4 尾 2 已完成；仅 `airport_nature` 表数值全 0 未参与属性计算 与技能冷却会话态
（不阻塞）。

**上一轮（2026-12-19）**：**ARM64 清单 B4 尾 选飞机/解锁/特殊飞机状态（schema v41）**：
`0x3A06→0x3A07`、`0x3A31→0x3A32`、`0x3A33`；新增 `KarosState::plane_valid`/
`special_display_type` 与 `karos_plane` 表，真机原 `PM_LayerUnionPlaneSign` 选泡泡神解锁
7 日/永久并显示驾驶中；基线 **vs 309 ×2** / pc **208**。

**更早（2026-12-19）**：**ARM64 清单 C1 批 6 收尾全量回归已通过（schema 仍 v40，无服务端代码改动）**：
收口审计确认 B 区冻结、B7 仅保留规则项、B4 相邻命令不阻塞、`stub_report` 无高命中核心桩。
arm64 AVD 服务重启 + 客户端冷启动 `M5 PASS (error get=0)`，录屏
`artifacts/c1_walkthrough_20261219.mp4`（180s）逐屏点通活动/体力→扭蛋→冒险章节岛(7/6/5)
→副本/3★详情→真实战斗 30058（3★，`0x27de in=3B -> out=255B`）→结算确定→试炼窟/
世界BOSS→道馆→转生条件页→头像框→培育室→概率公示→背包→任务→签到→邮箱，无 SIGSEGV；
战斗后 `level=3 exp=27 energy=179`、30058 `used=1` 经服务重启保持；转生后 level1 的
原生门槛 `赛场`(10 级) / `宝典`(60 级) 提示正常。`tools/coords.json` 补齐 C1 实测坐标
（含 `main_city.gacha/adventure/bag/...`、`egg_panel`、`chapter_island`、`dungeon_list`、
`dungeon_detail`、`battle_result.confirm`、`world_boss_panel`、`brood_panel` 等）；
新增 `tools/deploy.sh`（构建+self-test+ctest+重启+就绪等待，`--cold-start` 可选）并在
12384/12381 验证；回归后恢复 `/tmp/pkq_c1_before.db` 并清 WAL，终态 role_rank=1 /
level=1 / exp=0 / gold=48236974 / diamond=12780 / energy=180 / coin_buy_times=2；最终冷启动
`M5 PASS (error get=0)`，无 SIGSEGV；截图 `artifacts/c1_*_20261219.png`；基线
build / `--self-test` / ctest 1/1 / `vertical_slice` **308 ×2** / `persistence_check` **207**。
B 档清单（A/B/C，除 B7 规则项与明确不做项）收口，后续新玩法按 B7 规则走。

**上一轮（2026-12-19）**：**ARM64 清单 B6 概率公示面板已实现并通过 arm64 真机验收（schema 仍 v40，只读）**：
`cs_rate_info 0x5B69 → 0x5B6B`（4 类：扭蛋概率/装备礼盒/精灵蛋/其他礼盒）、
`cs_rate_class 0x5B6C → 0x5B6F`（按 M27 自建模型发万分比：扭蛋按 `BoxStarForDraw`
星级权重 7000/2500/500 等；装备/训练师/Z/钥石礼盒按同星真实池均匀分摊 10000；精灵蛋单行
100% 标 N 种等概率；金币箱 `金币*1000 100%`）、`cs_rate_search 0x5B70 → 0x5B71`
（回显 ids+keyword 后按关键词/id 过滤全部组）；`ResponseCommandFor` 补非连续
`0x5B69→0x5B6B`、`0x5B6C→0x5B6F`，`0x5B70→0x5B71` 不变。测试：`--self-test` 三映射断言，
`vertical_slice` 新增 B6 4 条 → **308 ×2**（两个 fresh DB），`persistence_check` **207**
不变，build/self-test/ctest 全绿。真机原入口：主城翻页 `(1012,1938)` → 概率查询
`(890,1938)` → 原 `PM_LayerRateMain`「道具概率查询」显示 4 类、扭蛋
`5星5%/4星25%/3星70%`、装备箱 `5.55/5.56%`、训练师箱 `4.34/4.35%`；搜索 `1` 经原
`CCEditBox`（IME 勾 `(1004,2141)` 提交）→ `0x5b70 ids=6 keyword=1 -> 0x5b71 404B` →
「搜索结果」类 4 组/21 行（1星装备箱/2星精灵蛋/6星精灵蛋/金币*1000）；日志
`rate info classes=4`、`rate class id=1/2/4 groups=6/7/16 rows=21/132/461`；
截图 `artifacts/b6_*_20261219.png`，无 SIGSEGV、无 DB 写入。下一刀 **C1 批 6 收尾全量回归**（已完成，见上）。

**上一轮（2026-12-19）**：**ARM64 清单 B5 转生真实规则已实现并通过 arm64 真机验收（schema 仍 v40）**：
`0x27B5 → 0x27B6` 成功分支不再只涨 `role_rank`：`role_rank 0→1`、`level=1`、`exp=0`；
`RoleLevelCapForRank(rank) = 300 + 300×rank` 并夹到客户端 `xml/role_level_exp` 的
600 级表顶（首世上限 300、转生后 600），`Role::AddExp` 按 `LevelCap()` 封顶，
`cs_version 0x300E` 的 `u16 maxLevel` 在登录前报 300、登录后按当前角色报 600；
成功回包前 pre-push `0x277C sc_role_update_exp {u64 0}` 与 `0x277B
sc_role_update_level {u16 1}`，客户端 `TK_RoleData` 立即刷新缓存。真机原入口
`队伍(94,2119)` → 训练师头像 `(81,272)` → `转生(287,1167)` →
`PM_LayerMainTrainerRank` 显示 `角色等级达到300级 (300/300)` → 点 `转生(540,1737)`
→ 日志 `role do_transmigration role=1 rank 0 -> 1 level 300 -> 1 cap=600` +
`pre-push 0x277c/0x277b`；主城顶栏当场 `等级 1 / 0%`，个人信息 `等级:1 / 经验:0/10`，
精灵成长面板队伍槽回到 20/40/60 级锁定态，道馆 11「烟墨道馆」仍「挑战」，重启服务 +
冷启动后保持，无 SIGSEGV。截图 `artifacts/b5_*_20261219.png`；基线 **vs 304 ×2 /
pc 207**（phase 34 + phase 52）；下一刀 **B6 概率公示面板**。

**上一轮（2026-12-19）**：**ARM64 清单 B4 飞机技能/升级已实现并通过 arm64 真机验收（schema v40）**：
`0x39D3 → 0x39D4` 按 `xml/item/megaaircraft` 当前模板 `<updateneed>` 扣 `20007` 金币 /
`20008` 钻石 / 其余背包道具并把 `karos.plane_level` 升到 `nextid`（status 0/1/2）；
`0x3A08 → 0x3A09` 从 Type 105 道具 `23101..23415` 按族取最高等级生成最多 4 槽技能行
（`0x39E5` 9B/行），成功回 `u8 pos + u32 useTime` 并进冷却，拒绝 1B（2 无效 / 3 被动 /
4 冷却 / 1 未报名）；`plane_level` 同时决定 `0x39E5/0x39E0` 的 `fly` 与 `speed`
（实测 `fly=2 speed=78`）；schema **v40** 增 `karos.plane_level`（v39→v40）。真机：原
`PM_LayerUnionPlaneSign` → 仓库/升级面板点 `升级 (540,1915)` 发 `0x39d3 -> 0x39d4`
（滑翔机→直升机，金币 −5,000,000 / 钻石 −1000，`artifacts/b4_plane_upgrade_before_20261219.png`、
`b4_plane_upgraded_20261219.png`）；`PM_LayerKarosMain` 画出三个 `PM_NodePlaneSkillButton`，
点第二槽 `(999,1560)` 发 `0x3a08 -> 0x3a09`（status 0，useTime 生效，按钮灰化 + 240s
倒计时，`artifacts/b4_skill_used_20261219.png`）；无 SIGSEGV。基线 **vs 303 ×2 / pc 202**。
下一刀当时指向 **B5 转生真实规则**（已完成，见上）。

**上一轮（2026-12-19）**：**ARM64 清单 B3 其余高命中桩已实现并通过 arm64 真机验收（schema v39）**：
`0x2D51 → 0x2D52` gather 五 kind 单 u32 行（kind1 已拥有精灵 `shape*10000000+gerId`，shape 夹
1..3 避开 `PM_AbsolvedEntranceWnd::init`/`spSkeleton_create` SIGSEGV；kind2/3 道具 id、kind4 空、
kind5 `xml/role_head_frame` 1..117）；`0x608E → 0x608F` 查询 + `0x6090 → 0x6091` 设置与
`0x4015 → 0x4016` 查询 + `0x4017 → 0x4018` 设置（`{u64,u8}`，`PM_CommonDataManager` /
`TK_TutorialManager`）落 schema **v39** 新表 `role_flag`；`0x348B → 0x348C` 4 区×5 场淘汰赛双
fighter 行（`fight_type=30+area`）；`0x38A8 → 0x38AD`（不是 +1）空喇叭；`0x41A3 → 0x41A4`
产蛋行/空孵蛋。arm64 真机冷启动 `M5 PASS (error get=0)`，六条全部实收（`0x2d51 out
291/139/139/3/471B`、`0x608e out 9B`、`0x348b out 2622B`、`0x38a8 out 3B`、`0x4015 out 9B`、
`0x41a3 out 26B`），无 SIGSEGV；原面板验证头像/头像框（`PM_ChangeHead` 15 帧）与培育室
（`PM_LayerBroodMain` 产蛋倒计时），截图 `artifacts/b3_*_20261219.png`；
`PM_LayerKingRaceGroup` / `TK_LayerHornMain` / `PM_LayerPkqBookMain` 入口实查不可达（已记录
证据，未用 Frida 伪造回包/删节点）；基线 **vs 300 ×2 / pc 200**。下一刀 **B4 飞机技能/升级**。

**上一轮（2026-12-19）**：**ARM64 清单 B2 活动中心 / 日常系统已实现并通过 arm64 真机验收（schema v38）**：
`0x2E7D → 0x2E7E` 活动列表（固定 10 个 FunctionManager/`xml/activatys` id，`isSpecial=1`
避免与内置 10 个函数入口重复建节点）、`0x2E86 → 0x2E87` 活动详情（回显 + 完整零值长帧）、
`0x2EA9 → 0x2EAA` 帝王签到、`0x4971 → 0x4972` 偶像王、`0x5A45 → 0x5A46` 公园时间
（仅 param 2 带时间）、`0x2649 → 0x264A` 问卷、tvcard `0x3AFD/0x3B00`、招财/领体力
`0x2790/0x279A→0x279C/0x278E/0x2EA7` 全部落地；`role.coin_buy_times` 升 schema **v38**、
快照字段 31，`role_daily` key 14/15/16 接任务条件 `2012` 招财 / `130` 活动中心领体力
（含 `0x4E8C` / `0x2782` / 货币推送）。真机：主城 `活动 (418,466)` 默认开招财页，
买 1 次 `0x279a in=3B -> out=14B` + 飘金币 30000、剩余 2/2→1/2；第 2 次后 0/2、第 3 次
客户端弹 VIP 上限框；`(306,394)` 切体力泉水、鱼盘 `(130,1520)` 发 `0x278e in=1B ->
out=1B` 鱼变鱼骨；冷启动后顶栏金币 `53.17百万→53.23百万`、体力 `120/120→180/120`、
招财 `0/2` 与鱼骨均保持，无 SIGSEGV。截图 `artifacts/b2_*_20261219.png`（8 张）。
基线 **vs 299 ×2 / pc 197**（含 B2 断言与 persistence phase 49 两条 + v37→v38 迁移）；
下一刀 **B3 其余高命中桩对应原面板**。

**上一轮（2026-12-18）**：**ARM64 清单 B1 扭蛋剩余三条已实现并通过 arm64 真机验收（schema 仍 v37）**：
`cs_box_item 0x2EE1 → 0x2EE2`（单开礼盒）、`cs_box_item_multi 0x2EED → 0x2EEE`（一键开箱
`count` 1..100 合并同类行）、`cs_box_shopboxdtl 0x2EF4 → 0x2EF5`（登录自动发，9 × u32 =
下一个本地零点）已由 `src/world.cpp` 真 handler 应答；`xml/item` Type 24 无概率列，按 id 家族
自建确定性礼盒池（金币/同星装备/精灵），开箱结果落库并 pre-push。真机：背包礼盒页
`(282,2119)` 开 84×1（`0x2ee1 in=2B -> out=10B`，金币 +500，库存 2→1）与 81×2 一键开
（`0x2eed in=6B -> out=10B`，金币 +1000，库存 2→0），登录 `0x2ef4 in=0B -> out=36B`
且只读探针 `tools/frida_shopdtl_state.py` 读出三卡 3×3 刷新时间 `1797609600`，原扭蛋面板
`(428,970)` 回归正常；无 SIGSEGV。截图 `artifacts/b1_bag_box_20261218.png`、
`b1_box_single_popup_20261218.png`、`b1_box_multi_popup_20261218.png`、`b1_egg_panel_20261218.png`。
基线 **vs 293 ×2 / pc 194**（含新增 slice2 断言与 phase 48）；下一刀 **B2 活动中心/日常**。

**上一轮（2026-12-18）**：**ARM64 清单 A16 转生入口/UI 已过，A 区 16 项全勾（schema 仍 v37）**：
从主城 `队伍(94,2119)` 点训练师头像 `(81,272)` 进 `PM_LayerFormationTrainerEquip`，
点 `转生(287,1167)`（`onRevive`）发 0x27b7→0x27b8（28B 七槽），打开原
`PM_LayerMainTrainerRank`「训练师转生」面板：`角色等级达到50级 (50/50)`、
`拥有0个3转精灵 (0/0)`、`通关普通副本第100章 (27/1)` 三行全勾，点底部
`转生(540,1737)` 发 0x27b5→0x27b6（status=1），日志 `role do_transmigration rank 0 -> 1`，
客户端随即发 `0x27d9 cs_battle_progress`（证明读到成功且 rank=1）；DB `role_rank=1`。
`试炼(798,2119) → 道馆(540,750)` 上滑可见第 9/10 章「扫荡」、第 11 **烟墨道馆**
显示「挑战」、第 12 绿岭 `通关转生后普通副本第30章解锁`；重启服务+冷启动后
`0x27f5 out=46B`、客户端 `TK_RoleData+0x1a4=1`，烟墨仍可挑战。截图
`artifacts/a16_trainer_equip.png`、`a16_trainer_rank_panel.png`、
`a16_dojang_ch11.png`、`a16_dojang_ch11_after_restart.png`。无代码改动，基线不变
（vs 287 ×2 / pc 192）。下一刀进入 B 区：**B1 扭蛋剩余三条**。

**上一轮（2026-12-18）**：**ARM64 清单 A15 龙穴面板真实入口/渲染已过（schema 仍 v37）**：
根因不是 CCB 缺赋值，而是旧线缆把岛屿 `targID` 发成 `100+nature`/106，
`PM_LayerDragonMain::init` 用 `(targID-1)` 索引 5 个槽位数组越界；改为 6 个活跃槽
`targID = nature = 1..6`（5 普通 + 6 大 boss；20 行 `dragonmine` 仍是模板）后，
`时空要塞(0x2c4) → 巨龙遗迹 → 进入战场(540,1958)` 发 0x3a23，服务端先 pre-push
6 槽 0x3a12（193B）再回 0x3a24（68B），原 `PM_LayerDragonMain` 直接打开且无 SIGSEGV；
画面显示 5 个首领 100% 血条、大 boss 倒计时、`龙灵宝箱`、`伤害排名` 与伤害/减伤 buff
文案，与 DB/协议一致（`artifacts/a15_dragon_panel*.png`、`a15_dragon_rank.png`、
`a15_dragon_plane_entry.png`、`a15_dragon_rules.png`）。`vertical_slice` 改为 6 槽断言
（**287 ×2**）、`persistence_check` phase 39/40 同步（**192**），build/self-test/ctest
全绿。下一刀 A16 转生入口与 UI。

**上一轮（2026-12-18）**：**ARM64 清单 A10–A14 家园与种植收尾已落地并完成 AVD 原面板验收（schema v37）**：
`homeland` 新增 `unlocked/monster_uid/mating_times/mating_cool_until/mating_add`
（v36→v37）；A10 收获尾补 `{u8 type=1,u32 coin}` 奖励模板并修正成熟判定
（`isMature` 只认 `endSecond == 0`，`SettleHomesteadRipe` 到期清 `end_sec=0` + 推
`0x4ef9 sc_homestead_update_machine`，`HomesteadMachineForWire` 统一归一化）；
A11 `get_info` 按 DB 已解锁前缀下发 + `0x4ef1` 顺序解锁（`0x4eec` 错误码 2..6）；
A12 朋友家园 `0x4eef/0x4f04`（离线 `LoadRoleById`、朋友加能量、日志 actor 名）+
左右箭头前置 `cs_home_get_friend 0x5149→0x514A`、`cs_home_cirrus_info 0x5152→0x5153`；
A13 合成 `0x4f0b` 64 条配方（36 xml + 28 mega）+ `0x4f09` 三态；A14 `0x4efa` 守护 +
`0x4f07` 同步、`0x4efc` 交配（冷却 3600s / +10%）+ `0x4f06` 广播。真机完成 A11 解锁、
A10 播种/成熟/收获（`PM_HomeLandHarvestEffect` 文案 `10.13千` + 金币入账）、A12 朋友
家园/地块面板、A13 背包合成 7210→7010 与 4501→5010 精灵（`0x28ea` 预推）、A14 交配；
截图 `artifacts/a10_*`～`a14_*_20261218.png`。基线 **vs 287 ×2 / pc 192**；12381
为当前 build，`data/pkq.db` 保留真机验收态。

**上一轮（2026-12-18）**：**ARM64 清单 A8 图鉴面板与 A9 宝典红点/推送真机验收已过**
（`M17_POKEDEX.md` / `M20_GERBOOK.md`）：A8 根因是 `PM_LayerCampaign::initSelectGer`
藏 HUD，`patch_client_loading.py` 三处补丁（`0x13DC728` 调 `onResetWnd`、`0x1767FF0`
prime `PM_PokedexManager`、`0x1766D04` tab 槽 null 守卫）+ 恢复 `0x1E4CDC0` 的
pushLayer 参数；真机无 frida 从主城 `(95,1182)` 打开原图鉴，tab 切换、宝箱领取
`0x2D5B`→`0x2D5C` + `0x2D57` 推送即时刷新、重启持久化。A9 新增 schema **v36**
`handbook_read`：`0x5AAD`→`0x5AAE` 清详情红点并落库，新精灵入包推 `0x5AAC` + 当前 tab
的 `0x5AA3`、系别升级推 `0x5AB5`，真机红点/推送/重启均验。基线升为 **vs 274 ×2 /
pc 185**。

**上一轮（2026-12-18）**：**ARM64 清单 A7 主城「冒险」原入口真机验收已过**
（`M8_DUNGEONS.md`）：根因是 `fix28` 把 `PM_AbsolvedInterface::allowShow` 补成
`false`，`PM_LayerCommand::initFunctions` 的 `bindEntry2Target(303, +0x1d8)` 因而
跳过 `PM_AbsolvedEntranceWnd`，底栏中间只剩空节点。`tools/patch_client_loading.py`
删掉该补丁并重新生成 `build/libgame_fix28.so`（其余补丁不变）；真机冷启动
`M5 PASS` 后主城底栏中间出现真实「冒险」按钮 `(540,2119)`，点击直接打开原
`PM_LayerAbsolvedIland`，点第7章发 `0x27db` 进入原 `PM_LayerDungeonUnit`（30 个
副本节点）→ 点首个副本打开原 `PM_LayerDoungenDetail`，并可逐级返回主城；无 frida
注入面板，DB 未改动。

**上一轮（2026-12-18）**：**ARM64 清单 A5 下一章解锁/切页真机验收已过**
（`M8_DUNGEONS.md`）：`sc_battle_progress` 改为**每页一行 frontier**
`{u8 type, u16 dungeonId, u16 chapterId, u16 dungeonCount}` + 末尾 `u8` 页提示
（`1/2` 强制普通/群岛页，服务端发 `0` 保持当前页签）；旧实现每章一行且下一章
`dungeonId=0`，章节岛不刷新/点不进。第三章奖励列表改按全部有星章节独立聚合，
修掉整页清完/换章前沿计算。真机重置 role 后从原副本详情点「挑战」打通 30001、
30002（两场 3 星），章节岛即刻显示第1章 `6/6`、第2章 `0/6`、第3章尚未解放；
困难页签显示困难第1章 `0/30`、第2章未解放，切回普通保持；点第2章进入自己的双副本
层（`cs_battle_info(1,1002)`）。服务端重启 + 冷启动后保持；恢复验收前 db 后章节岛
显示第5/6章 `24/24`、第7章 `0/30`、第8章尚未解放。`vertical_slice` 新增
`battle_progress` 尾字节消费与换章断言、`persistence_check` 新增 frontier 跨重启断言；
基线升为 **vs 272 ×2 / pc 184**。

**上一轮（2026-12-17）**：**A6 真战斗动作流/伤害排名真机验收已过**
（`M8_DUNGEONS.md`）：`WriteStructDatas` 改为 2 个单位 + 按 `BattleResult.log`
重建真实动作流（回合 `10` / 攻击 `21` / 受击 `51`+负 HP delta，`+0x40` 填双方
真实总伤害、`+0x48 harm=0`），`sc_fight_request` 不再是 mode 0 空流；真机从章节
地图打 30001 逐回合攻击/受击、HP 条下降，结算页 `妙蛙种子 288 (100.0%)`、3星、
训练师经验12、金币12，无崩溃。`vertical_slice` 新增动作流解码器并同步 5 处断言，
`persistence_check` 武道馆/竞技场/龙穴解析同步；当时基线 **vs 271 ×2 / pc 183**。

**上一轮（2026-12-17）**：**ARM64 清单 A4 章节 Boss 宝箱真机闭环已验**（`M8_DUNGEONS.md`）：
章节岛 `PM_NodeAbsolvedIland` 宝箱 `(719,1628)` → 原 `PM_LayerBossBoxDetail` 预览
（Boss 果然翁 7★，金币 500.00千 + 6 件牧神装备 + 木材/石头×60）→ 点「领取」左半
`(490,1560)` 发真 `0x27f1 in=5B -> out=88B`，回包前 pre-push `0x2975/0x2976/0x277d/
0x277f/0x27c3`；屏幕飘 9 条奖励提示、宝箱变空箱，DB `chapter_reward(1,1001,claimed=1,
boss_claimed=1)`、role gold 2624765→3124765、item 10313–10318 各 1 / 20072
10000→10060 / 20073 0→60；再点只显示「已领取」且不重发 0x27F1；服务端重启 + 冷启动
后顶栏 `3.12百万 / 8982 / 1920` 且点开仍「已领取」。修复：`sc_battle_progress` 的
`hasBossReward` 实为状态码 4/5/6（旧 1/0 使详情走默认/已领分支且无回调）；0x27F2
补 `u16 rewardRows + rewardRows × p_reward_info2/TK_RewardData`；奖励/货币 pre-push。
vs 10e 改状态 4→5 与奖励行（含整帧消费），pc 阶段 5 同步；基线仍 **vs 271 ×2 /
pc 183**。**A3 星级宝箱同日已验并保留**：`PM_LayerDungeonUnit` 底部
`PM_NodeChapterReward` 宝箱 `(969,2063)` → 原预览「6星关卡宝箱」→ 点「领取」左半
`(440,1381)` 发 `0x27e9` → `0x27ea out=36B`，回包前 pre-push
`0x2975/0x277d/0x277f/0x27c3`，四条获得提示飘出、宝箱图标当场变灰空箱、顶栏钻石
8882→8982；再点按钮为禁用「已领取」且不重发请求；重启服务端 + 冷启动后宝箱仍空箱、
点开仍「已领取」。顺带修了两个帧缺陷：0x27EA 改为真实格式 `u8 status + u16 领后
rewardState + u16 行数 + 行数 × p_reward_info2`（旧回包漏行数、把 chapterId 当
echo），`cs_battle_info` 末尾 `starRewarded` 改为持久化位图（旧硬编码 0，冷启动图标
复原）。**A2 副本扫荡真机闭环同日已验并保留**：原 `PM_LayerDungeonUnit` 扫荡 3★ 30001
扣体力/次数、奖励与重启保持，修 `p_reward` 第三张 `p_ger_view` 列表、次数扣减语义与
pre-push。**A1 扭蛋面板真实闭环同日已验并保留**：原面板三卡/免费/单十连/弹窗/重启
保留，修 `SaveItems` 归零复活、`0x297b` 幽灵行、`0x28ea` 精灵入包推送与回包前
pre-push。当前协议实现 **128 / 1254** 条带命令号。

**M7 已收口，M8（副本与章节链）切片 1–11 已落地**（规格见 `M8_DUNGEONS.md`）；
**M9（经济系统）切片 1–2 已落地**（买体力、商店购买，规格见 `M9_ECONOMY.md`）；
**M10（邮件）切片 1–3 已落地并真机验过**（收件箱 / 领取 / 批量领取 / 删除 /
**线上产出渠道**，规格见 `M10_MAIL.md`）；顶栏同步已收口：0x277D/0x277F 推货币，0x2782 推体力 +
倒计时，`cs_role_info` 按**真实的 62 字段**下发（旧「93 字段」是线性扫描的误读，
金币/体力因此一直是 0）。**M11 道馆 4/4、M12 引导状态、M13 竞技场切片 1–3 + 13.5 每日
结算**也已落地（`M11_DOJANG.md` / `M12_GUIDE.md` / `M13_ARENA.md`）；顶栏/背包的道具
同步也已收口（`0x2975` 增量帧，`PROTOCOL_REAL.md`「追加五」）；**M14 世界BOSS 勇气鼓舞
（`cs_nanm_buff` 0x3075）已落地并真机验**（`M14_NANM_BUFF.md`）；**M15 新签到切片 1–3
（`cs_dSign_info` 0x4206 / `cs_dSign_sign` 0x4208 / `cs_dSign_reSign` 0x420A /
7 天箱 `cs_dSign_get_sevenReward` 0x420C / 月奖 `cs_dSign_get_monReward` 0x420E /
喂养 `cs_dSign_mark_mon` 0x4210）也已落地并真机验**
（`M15_DSIGN.md`）；**M16 任务切片 1–5 均已落地并真机验**（`cs_task_get_info`
0x4E87 六类下发 + `cs_task_operate` 0x4E89 领取状态机；**活跃度宝箱** `xml/task`
70001–70020 + 条件 `2222` 读背包 `20038` + 日常条件 `2011` + 每日重置；**日常计数器**
`role_daily` + 条件 `131` 买体力 / `145` 消耗钻石；**世界首领时段** `3004`/`3003`
+ `PKQ_DAILY_CLOCK`；**任务变化推送** 0x4E8C，计数器一动就推受影响的日常行 /
20 个宝箱行，开着的面板和宝箱当场刷新，不用冷启动；顺带修了日常任务隔天重领
不重写 `task.day` 会导致每天无限领的 bug，规格 `M16_TASK.md`）；当前 schema **v31**。
**M17 图鉴收藏切片 1+2 已落地**（2026-11-12）。
切片 1：`cs_gather_manual_info` 0x2D59 → 0x2D5A、`cs_gather_manual_info_for_tag`
0x2D54 → 0x2D55。切片 2：`cs_gather_manual_collect_draw` 0x2D5B → 0x2D5C（`xml/pokedex_reward`
六箱，`u8 status` + 奖励行）、推送 `0x2D57 sc_gather_manual_update`、schema **v27**
（`pokedex_claim`）。**切片 2 纠正了切片 1 的一个语义错误**：0x2D5A/0x2D55 里的
`p_collect_unit` 不是 `xml/ger_handbook_task` 的收集任务行，而是**图鉴宝箱**行
（`taskID` = `rewardid`，`type` 1 普通 / 2 闪光，`tag` = tab）；那 83 条
`ger_handbook_task` 只被宝典的 `PM_GerHandBookManager::initTaskConfig` 读，已经不再
塞进图鉴帧。`state` = 0 未达成 / 1 可领取 / 2 已领取。真机（HEAD 二进制 + schema v27）：
客户端解析出 `global n=2`、每个 tab `collect=2`，在客户端里发 0x2D5B 领走 tab 2 的
1003 → 库里有行 → 客户端内存里的那只箱子被 0x2D57 推送从 `s1` 变 `s2`。
**面板本身仍打不开**（只有战役层会 `PM_LayerPokedex::create`，主城底栏开的是宝典），
入口问题与宝典（10 条 `cs_gerBook_*`）都在 `M17_POKEDEX.md` §4，批 3 处理。
**M20 宝典切片 1 已落地并真机验（2026-11-12，schema v28）**：`cs_gerBook_info`
0x5AA1 → **0x5AA3**（八 tab 的已收集行）、`cs_gerBook_task` 0x5AA7 → **0x5AA9**（83 条
`xml/ger_handbook_task` 收集任务 + 进度 + 奖励）、`cs_gerBook_commitTask` 0x5AAA →
**0x5AAB**（领取，`handbook_claim` 表）。**这一批第一次打通「原 UI 一条闭环」**：
主城底栏 `(241,1938)` = `PM_NodeGerHandBookEntry` → 面板打开 → `4星` tab 显示
`已收集 8/108`、8 只里三只有名字 → `收藏奖励` 列出 83 行 → 点 `领取`（角色补到 30 只
5 星精灵后 1401 变 30/30）→ 库里有行、顶栏金币 +15 万 / 钻石 +300。三个要点：
**① 宝典是唯一一批应答号不是「请求+1」的命令族**（+2 / +1 混着，
`ResponseCommandFor` 里加了表）；**② 面板的格子是客户端自己从 `xml/ger_handbook`
的 797 行建的**（`initConfig @0x13cdf94`），服务端只回答「拥有哪些 (gerId, rank)」；
**③ `xml/ger_handbook_task` 没有奖励列**，奖励是本服务端模型（`sum_max×5000` 金币 +
`sum_max×10` 钻石），真机截图里的「90.00千 / 180」就是它。规格 `M20_GERBOOK.md`，
断言 vs 27/27b/27c + pc phase 36，探针 `tools/frida_gerbook_state.py`。
**批 3 切片 2（跨服排行 `cs_gerBook_rank` 0x5AA4 → 0x5AA6）已落地并真机验
（2026-11-12，无 schema 变更）**：反编译把行布局钉死在 9 个字段（`u16 rank,
string name, u32 zone, u16 score, u32 gerId, u16 form, u32 obtainTime, u16 +0x24,
u8 +0x26`；`setInfo1 @0x1b3b268` 用 `[%d区]` 与 `%d` 两个格式串把「区服」和
「已完成数量」分开）；排行值 = 角色拥有的 `(ger_id, rank 0)` 图册行数（与八 tab 同一
集合），名单 = 本进程 `roles_`，页大小 10；**`getIsNextRankPageSuccess` 是唯一翻页
判据**（空页且 `page != 1` → 清 0 → 客户端弹「最后一页了」并回退页码）。真机：宝典 →
`(103,755)` → 金牌 `vsh11106` / `[1区]` / `22` / 走路草卡，底部常驻自己那行；另开一条
会话登 `guest` 后变成两行；点右「翻页」`(928,1771)` 弹「最后一页了」。四点残余
（离线角色不入榜 / 获得时间恒 0 所以那格永远写「还未捕捉」/ 「最近收集」其实是图册行
id 最小 / 无排名变化）都记在 `M20_GERBOOK.md` §4.1。
**批 3 切片 3（限时季 + 限时榜 + 两张奖励榜）已落地并真机验（2026-11-12，无 schema
变更）**：`cs_gerBook_timeLimitInfo` 0x5AB6 → 0x5AB7（`u32 start, u32 end, string des`）
发的是**本地周**（周一 00:00–周日 23:59:59），因为客户端的 `isOpenLimitRank()` 就是
`start < serverTime < end`，而 server time 来自 `cs_account_heart` 0x271D ——
窗口一包住当前时间，排行窗口的页签就从 2 个变成 **4 个**（收藏总榜单 / 总榜周奖励 /
限时收藏 / 限时奖励预览）；`cs_gerBook_timeLimitRank` 0x5AB8 → 0x5ABB 每行比 0x5AA6 多
一对 `u16`（`owned/797`）和一个精灵数组（每个图标 `1/1`），翻页判据在 manager+0x164；
`cs_gerBook_rankReward` 0x5AAF → 0x5AB1 与 `cs_gerBook_limitRankReward` 0x5ABC → 0x5ABD
是 `u16 n` + `n × {u16 from, u16 to, p_reward_info2}` 的**纯预览**（奖励格没有 click
selector）。真机：四个页签全亮、限时收藏行 `22/797` + 精灵条、日期区间与描述正常、
两张奖励榜的降位奖牌与金币/钻石图标都对。
**M18 批 0 已全部收口（2026-11-12）**：`0x2902` 资质预览（现在带行）、升级 `0x28B6`、
升星/进化 `0x28B8`、**资质 `0x2900`** 四条命令都在，各有真机读数；schema v25；规格
`M18_GROWTH.md`（§4.1 升级/升星、§4.2 资质与「进化」归属、§4.3 精灵记录布局），
总路线 `PLAN_B.md`。三件事要点：

1. **「进化」tab 的确认命令就是 `0x28B8`**（不用再抓包）：`PM_LayerFormationMain::
   onEvoClick` 把子页设为 7 → `RefreshCurrentLayer` case 7 建
   `PM_NodeGerRankUpNewPanel` → `onCommit` 材料数组非空时 `cs_ger_up_rank`；真机点
   `(397,1300)` 打类名也是这个面板。上一轮判「材料不足不发包」是对的，只是漏了
   「材料」= 手里另一只同型精灵。
2. **资质模型**用了客户端自己的表（`xml/ger_intelligence/ger_intelligence_level` 85 行
   累计阈值 + `_item` 的 20327/20328 倍率）：代价 10× 20326，祭品精灵的资质经验 ×
   道具倍率进目标经验池，等级查表。成功再补两帧 push：`0x2976` 新道具数 + `0x28be`
   删祭品（`0x28b9` 不需要，它自己删）。
3. **精灵记录是 78 字节，不是 151**（旧表是线性扫描把失败路径的读也数了）：前 54 字节
   偏移一样，所以单精灵一直看着对；**两只精灵时第二只会错位**，本轮播第二只才暴露。

**M19 批 1（转生）已落地**：`cs_role_can_transmigration` 0x27B7 → 0x27B8
（7×u32：canRank / battleNormal / battleHard / needLevel / needGer / needNormal /
needHard）+ `cs_role_do_transmigration` 0x27B5 → 0x27B6（u32，**1 = 成功**），
schema **v26** 的 `role.role_rank`；**道馆 11–16 现在要求 `role_rank > 0`**
（表里它们的 `lockdesc` 就是「通关转生后普通副本第N章解锁」）。规格
`M19_TRANSMIGRATION.md`。
**顺手修了一个真 bug**：`sc_role_info` 第 55 个字段是 `TK_RoleData::setRoleRank`
（+0x1a4）= **转生等级**，我们一直往里写 `pvp_rank`；frida 读回来是
`role_rank = 1996`，于是客户端以为早就转生过，`PM_LayerFormationMain::init` 那句
"rank==0 才问 0x27B7"永远不成立，转生面板的条件从来不会被请求。竞技场「当前排名」
读的是 `0x2A32` 帧头，不走快照，所以改它不影响竞技场。真机读数：修后
`role_rank=0 / can_rank=1 / need=(50,0,1,0)`，发一次 0x27B5 后 `role_rank=1`、
道馆 state 11 从 1 变 2。**注意**：官方要求表不在任何 decoded 文件里，
`needLevel=50 / needNormal=1 / needGer=0` 是我们写明的模型。

**批 0 第二刀（成长确认命令）已落地**：升级 `cs_ger_eat` 0x28B6 → `sc_ger_eat`
0x28B7（`{u64 uid, u32 berry, u32 n}`，每果 100 经验、按 `100+50*level` 升级）与
升星 `cs_ger_up_rank` 0x28B8 → `sc_ger_up_rank` 0x28B9（`{u64 uid, u64 material}`，
吃同型同星材料、`star+1`）。成功/拒绝/落库/重启共 **6 条**新断言（当日 vs 164、pc 133；
本轮批 0 收尾后是 **168 / 138**）。
**顺手修了一个真 bug**：`Repository::SaveGers` 原来只 INSERT/UPDATE 不删行，从
`role->gers` 移除的精灵会在下次登录被 `LoadGers` 复活（升星材料等于白送），现在对账删除。
规格见 `M18_GROWTH.md` §4.1。

**批 -1（自建 UI 面板）已完成**：`tools/frida_dev_panel.py` 能在活着的客户端里
画出自己的面板、翻页、**自己拼 SocketRequest 发包**、并 peek 回包上屏。
实测 3 条命令（`0x2c9c` mail_unread / `0x4e87` task_info / `0x2d59` pokedex_info）
3 条回包全部渲染，数值和已知数据一致（收集任务 83 条 / 每日任务 76 条 / 任务 id 40019）。
规格与五个坑见 `CLIENT_HARNESS.md` §9；**最关键的一条：`CCMenu` 不能嵌在普通
`CCNode` 里，必须直接挂 running scene，否则点击全被吞**。批 4 的前置因此解除。

**方向调整（本轮确认）：目标不是改 APK，而是把客户端代码取出来。**
流水线已打通并实测（`reverse/CODE_MAP.md`）：`libgame.so` 88,395 个函数可批量
反编译成可读 C（246 ms/函数，全库 ≈5.8 CPU 小时），mangled 名用现有 91,995 条
demangled 表还原（未命中 0）。**第一个战果**：排队里的 ① 直接读出了布局——
`cs_ger_intelligence_up_preview` = **0x2902 in 单个 u64 gerUID，期望应答 0x2903**。
模拟器/frida 从此降级为回归验证。详见 §5.0.B。

**客户端侧还有一个杠杆：可以在活着的客户端里自建 UI**（本轮最小验证已通过，
`tools/frida_overlay_probe.py`，判据与符号表见 `CLIENT_HARNESS.md` §8）。
实测：`CCLabelTTF::create` + `addChild(running scene)` 能把 `开发面板 1354 条命令`
渲染在星空上，中文用客户端自带的 `hyxzyj.ttf`；拆自己的节点安全（对比 §4 里
“别用 frida 拆游戏节点”）。**两个硬约束**：调用必须在 `Interceptor.onEnter` 里
同步执行（脚本顶层或 `setImmediate` 都会 `ClassNotFoundException:
org.cocos2dx.lib.Cocos2dxBitmap` → abort，因为 Frida 自建线程的 `FindClass` 走
boot classpath）；`bool` 形参要传 `0/1`。**这意味着“找按钮”不再是唯一验证手段**——
但面板本身还没做，见 §5.0.A。

M6 全链路真机打通：主城 → 试炼 → 试炼窟 → 世界BOSS 面板 → 挑战 → 战斗 →
结算（`造成伤害` 由 `ResolveBattle` 算）→ 连打 → 战报（`0x307D`）→ 领奖
（`0x30A5` + 金币图标弹窗）；队伍 → 布阵 的 `有效星级: 5`。

| 提交 | 内容 | 验证程度 |
|---|---|---|
| `6ffb49b` | `0x307D` = 最后一击 + 累计伤害降序（贡献榜）| 真机截图 + 断言 |
| `cccd660` | 榜单 + 领奖标记落 `world_boss` 表 | 断言 |
| `53fb59d` | 伤害改由 `ResolveBattle` 算，结算与榜单同一个数 | **真机**（结算 992 / 血条 992→1.98千）+ 断言 |
| `7330e08` | 赛季 `end_time` / 最后一击落库，到期翻篇清榜 | **真机**（倒计时连续）+ 断言 |
| `2baf827` | 修 `0x3082`→`0x308B`：面板被自己的 push 推死过 | **真机**（面板可达） |
| `27ace7f` | 战斗结果立即落库（原来只靠 1 Hz 自动存档）| 断言（阶段 5）|
| `292e479` | 阵型宝石 1 星 → 5 星 | **真机**（`有效星级: 1 → 5`）|
| `1dc278a` | schema 迁移（`user_version` + 分步 `Migrate()`）| 断言（阶段 6，v1 旧库原地升级）|
| `c3fbadd` | 离线能量恢复（`energy_updated_at`，在线/登录/扣能量共用一套）| 断言（阶段 7）|
| `7493db6` | `cs_item_use` 应答前落库（原来漏存）| 断言（阶段 8，**SIGKILL**）|
| `0c2e4e0` | 赛季参数进表（schema v3：boss/level/max_hp/duration/reward）| 断言（阶段 9，改库即改面板）|
| `200e257` | P1-1 定性：`TK_EventLastReport` 只有一份，「前回战报」= 上一场 | 反编译证据 |
| `b4808c3` | `cs_battle_progress` 改真布局（原来整段错位，副本界面一直是乱码）| 断言（frontier 1001→1002）|
| `f79c1ca` | 修 `vertical_slice` 两条“假设空榜”的断言（同一 db 连跑两遍才真绿）| 断言 |
| `6990667` | 星级：`stage_clear` 表（schema v4）+ perfect/totalScore；敌人改成副本表里那只 | 断言（三星 1001、重启后仍在）|
| `e8881eb` | 副本接链：`DungeonProto`（967 个）+ `dungeon_clear`（schema v5）+ `cs_battle_info` 真布局 + 按副本扣能量 | 断言（status 4 拒锁、30001→30002→1002 解锁、重启后星级不变）|
| `d2ace77` | 星级宝箱：`cs_battle_star_reward`（0x27E9）+ `chapter_reward`（schema v6）+ `rewardState` 位图 | 断言（10101 到账、重领拒绝、重启后仍在）|
| `23e6922` | 章节 boss 宝箱：`boss_reward` 表 + `cs_battle_obtain_boss_reward`（0x27F1）+ `hasBossReward`（schema v7）| 断言（500000 金币 + 8 组道具、重领拒绝、重启后仍在）|
| `cd96488` | 每日次数 + 付费重置：`dungeon_attempt`（schema v8）+ `restTimes`/`resetTimes` + `cs_battle_reset_dungeon`（0x27EB）| 断言（用光回 status 2、重置回满、跨天回满、重启后仍在）|
| `7823e27` | 特殊副本：`chapter_special.xml` 39 行 + `cs_battle_elite`（0x27FE→0x2800）/`get`（0x2801→0x2802）/`refresh`（0x2803→0x2804）+ 挑战复用 | 断言（列表 39 项、预览奖励、rank 记通关、重启后仍在、type 不符被拒）|
| `11e53cb` | 困难页/群岛页：`chapterlist2`（页 2）+ `chapterlist3`（页 4），`type` 改成**页 id**（1/2/4），每页一条前沿 | 断言（三页各一行、两页副本可挑战、`highest_stage` 不动）|
| `4e1436f` | 扫荡：`cs_battle_dungeon_raids`（0x27E6→0x27E7）+ `p_reward` 格式 + 3 星门槛 | 断言（扫荡给奖励、扣体力/次数、没 3 星回 4、未知副本回 5）|
| `7e8f752` | 战斗包体改成 `structDatas` 布局（`u16 mode`，mode 0 = 空动作流）| 断言（`mode == 0`、`count == 0`，全部挑战解析走新 `challenge()`）|
| `8ccb10f` | **结算包体**：status 1 + `sc_fight_request`(mode 0) + `sc_fight_reward` + `sc_fight_sore`；修扫荡 `p_reward` 尾字段 | 断言（`score == 3`、`win == 1`、`status == 1`）|
| `8e9859a` | **M9 切片 1 买体力**：`cs_role_buy_energy` 0x2779→0x277A + `role_buyenergy` 价格曲线 + schema v9 | 断言（50/50/100 钻石曲线、拒绝、SIGKILL 存活）|
| `6bfba72` | **M9 切片 2 商店**：`cs_shop_buy` 0x29D0→0x29D1 + `cs_shop_buy_num` 0x29CD→0x29CE + `MoneyType` 钉死（currency.xml）+ schema v10 | 断言（500 金币买 12001、限购 8、货币 2/3/6、VIP 7、SIGKILL 存活）|
| `30e381a` | **M10 切片 1 邮件**：`cs_mail_unread_num` 0x2C9C / `cs_mail_info` 0x2C89 / `cs_mail_draw_reward` 0x2C8E + `sMailCell` 记录布局（`TK_MailsOperator::insert`）+ schema v11 | **真机**（列表 / 详情 / 获得图标 / 领取 / 红点）+ 断言（7 条 + SIGKILL 3 条）|
| `feac5e2` | **顶栏货币推送**：`sc_role_update_coin` 0x277D `{u64 金币,u64 徽章}` / 0x277F `{u32 钻石}`（当时误改成 93 字段，已由本轮修正） | 断言（ payout/spend 两路推送）+ 真机（等级 5 / 经验条 99% 恢复）|
| `4302c36` | 登录时补一帧 0x2782（体力条随快照刷新）；`0x27CB` 证明推不动（frida 对照）写进 `world.hpp` | 断言（3b）+ 真机（120/53104）+ frida |
| `7c02178` | **顶栏收口**：`cs_role_info` 按真实 **62 字段**下发（旧「93 字段」是线性扫描误读，金币/体力落在帧外）+ 体力推送 0x2782 `{u16 体力, u32 下一点绝对时间}` | 断言（62 字段全消费、13f/13g 推送、阶段 7 倒计时）+ SIGKILL；**真机待验** |
| `32cf920` | **M10 切片 2 邮件**：`cs_mail_draw_all` 0x2CB6→0x2CB7（聚合一个 `p_reward` 块）+ `cs_mail_delete` 0x2C90→0x2C91 + `p_reward`/`TK_RewardData` 布局 | **真机**（批量领取弹窗 + `经验果实*3` + 「没有邮件可领取了」+ 详情「关闭」删信）+ 断言（7 条 + SIGKILL 1 条）|
| `932fa4e` | **世界BOSS 面板数值**：新增 `0x3073`（`sc_nanm_init_state`）推 `u64 血池已掉` + `u64 个人累计`，`0x3084` 改发血池值；血量池 `NanmMaxHp()` 表推导 20,340，每场奖励 `伤害/10` 金币 | **真机**（结算 造成伤害 992 / 金币 99，面板 `992/20.34千` + `累计伤害:992 4.87%`，关掉重开仍是 992）+ 断言 |
| `8240f66` | **`frida_ui_text.py` 坐标可用**：`world()` 补上 scale/anchor/`ignoreAnchorPointForPosition` 三段折叠（原来只累加 position），tap 改成内容框中心；逻辑→设备映射改成 CCEGLView 的 `frameSize 1080x2063 + 窗口 y=145 + 均匀 1.6875`（旧公式 `1.9131` 在屏幕顶部差 ~110 px）；新增 `--nodes` 列 `PM_/TK_/CCMenuItem` | **真机逐像素**（顶栏 `5.89千(363,360) / 120/120(996,360) / vsh11106(309,247) / 99%(1026,298)`，底栏 `队伍(94,2119) / 背包(282,2119) / 试炼(798,2119) / 竞技场(984,2119)`）|
| `4f96c42` | **M11 切片 1 道馆 info**：`cs_battle_dojang_info` 0x27F5→0x27F6 按真实布局（`u32 剩余扫荡次数` / `u32 已买` / `u16 n + n×{u8 章节,u8 状态}` / `u32 可买`，**没有第五块**）+ `xml/dojangchapter`（16 行，`unlockchapterid=1006` 门槛）+ `DojangFeatureOpen`/链式解锁 + `tools/seed_chapter_progress.py` | **真机**（`剩余扫荡次数:3`、枯叶道馆出来 `挑战`、点它服务端收到 `0x27F7 in=1B`）+ 断言（vs 6c：16 章全 1；persistence 阶段 10：清完 1006 → 1 号章 = 2）|
| `f5af11e` | **M12 切片 1 引导状态**：`cs_role_get_guide_state` 0x27A9→0x27AA（单个 `u16`，不是 status+state）+ `0x2798`（`u16`，**不回包**，客户端跳过引导报 189）+ `0x27AB`→0x27AC（`u8 1`）+ `role.guide_state`（schema v15）| **真机**（冷启动 #1 弹引导 → 跳过（`0x2798=189`、库 `guide_state=189`）→ 冷启动 #2 直接进主城，不再重放）+ 断言（vs 3c、persistence 阶段 14）|
| `00c0372` | **M11 切片 4 道馆买次数**：`cs_battle_dojang_buy` 0x27FB→0x27FC（`u32 次数`，不是价格）+ `xml/allbuy` 第 1 行价格表（`PM_BuyChanceManager::getCost`，20008 钻石 200/400/600，下标 = 今日已买）+ 扣钻石/`dojang_daily.bought` 同一事务 | **真机**（`+` → 对话框 `消耗 200` + `今日还可购买 3 次` → 购买 → 剩余 2→3、钻石 10000→9800；再买一次对话框变 `400`/可买 2 → 剩余 4、钻石 9400）+ 断言（vs 6f、persistence 阶段 13）|
| `c8bce43` | **M13 切片 1 竞技场列表**：`cs_pvp_get_list` 0x2A31→0x2A32 按 `TK_DataPVPManager::sc_pvp_get_list @0x1c764dc` 真布局（u16 当前排名 + u16 数量 + 每行 `u32 roleID/u8 isMale/u16 level/u8 title/string name/u128 战力(高 64 位在前)/u16 排名/u32 head/u8 vip` + u16 历史最高）+ 5 个 NPC 阶梯（排名 -1..-5，落在 `canFight` 窗口）+ `role.pvp_rank`/`pvp_best_rank`（schema v16）+ role_info 第 20 字段 = 15/15、第 55 字段 = 排名 | **真机**（竞技场面板 5 行对手 + 自己的行 + `当前排名 2000 / 历史最高 2000 / 剩余次数 15/15`，`决斗` 按钮全亮）+ 断言（vs 3d 两条、persistence 阶段 15 两条）|
| `f2b2d28` | **M13 切片 2 竞技场开战**：`cs_pvp_fight` 0x2A34→0x2A35 按 `TK_DataPVPManager::sc_pvp_fight @0x1c76278` 真布局（`u8 status` / `u16 flag` / `structDatas` / `u16 新排名` / `u32 奖章` / `u32 徽章` / `u32 reward`）+ 5 个状态码语义 + `pvp_day/pvp_used`（schema v17，每天 15 场）+ `badge/pvp_point`（schema v18，胜场按对手等级发 100/20）+ 胜则名次前移、败则不动、0x2784 推剩余次数 | **真机**（`决斗` → 战斗 → 胜利页 `徽章 700 / 竞技场奖章 140 / 排名变化 1998→1996` → `确定` → 排名提升弹窗 → 退出重进面板 `当前排名 1996 / 历史最高 1996 / 剩余次数 11/15`）+ 断言（vs 步骤 20 五条、persistence 阶段 16 两条）|
| `b216cb7` | **M11 切片 3 道馆扫荡**：`cs_battle_dojang_harvest` 0x27F9→0x27FA（`u8 章节`）+ `dojang_daily`（schema v14，`day`/`sweeps_used`/`bought`）+ `剩余扫荡次数` 由该行推导（跨天自动回满）+ 只允许扫已通关章节、奖励与战斗胜利同款两个碎片、应答前落库 | **真机**（`剩余扫荡次数:3` → 点 `扫荡` → 服务端 `0x27f9 in=1B` → 面板变 `2` + 「大翼黑龙石碎片*1 / 炎系键石碎片*1」→ 返回再进仍是 `2`；库 `dojang_daily=(1,20261109,1,0)`、背包各 1→2、`user_version=14`）+ 断言（vs 6e、persistence 阶段 12）|
| `743746c` | **M11 切片 2 道馆战斗**：`cs_battle_dojang_fight` 0x27F7→0x27F8（`u8 章节`，不是 int）+ `dojang_clear`（schema v13）+ 链式解锁 + 一部分`WriteStructDatas`（**兵表不能为空，否则 `TK_SceneGame::loadArmy+468` SIGSEGV**，副本结算同一个坑一起修）+ 敌人由 `gerImage` 反查 `general`（第1章 7200 大翼黑龙）| **真机**（挑战 → 胜利页 + 两个碎片 → 确定 → 卡片变扫荡 → 重开面板下一章变挑战；世界BOSS 结算复验 `造成伤害 992 / 金币 99`）+ 断言（vs 6d、persistence 阶段 11）|
| `9c0e0ad` | **M13 切片 3 竞技场商店**：`cs_shop_buy` 0x29D0 加 `MoneyType 11`（竞技场奖章 = `role.pvp_point`）+ `PushCurrency` 每次货币变化多推一帧 `0x27C3`（`sc_role_update_pvppoint @0x1f3265c`，`u32 → +0xa0`，商店右上「拥有」读它），零新命令（`OnClickPvpShop @0x13037c0` = `create(20000)`，`购买` 走原 `PM_CommonShopUnit::onBuy`）| **真机**（赛场 → 竞技场 → `商店` → `转生材料` → 月亮精华 30 → `购买` 1 个：服务端 `shop=20000 goods=52003 money_type=11 cost=30 pvp_point=140->110`、面板「拥有」140→**110**、库 `pvp_point=110` / `item 20018 ×1` / `shop_purchase (1,52003,1)`）+ 断言（vs 步骤 20b 五条、persistence 阶段 17 两条）|
| `d2be3b2` | **道具增量同步**：`World::PushItems` 在 `GrantRewards` 的七个调用点后面跟一帧 **`0x2975 sc_item_new`**（`u16 count` + 每 stack `u64 uid` + 38 字节 record；命中 uid 就覆盖，不清包——`0x2984`/`sc_item_bag` 会先删光所有 `ItemData`，开着的面板会拿野指针），修掉「买完/领完背包要重登才看到」| **真机**（再买 1 个月亮精华：`push cmd=0x2975 out=48B` 紧跟 `0x29d0`，不重登开背包 `×1 → ×2`，库 `item 20018 = 2`、`pvp_point=80`）+ 断言（vs 13d、20b 各一条）|

| `c6d3c9f` | **M10 切片 3 线上产出渠道**：`World::DeliverMail`（已加载走 `Role::AddMail`+`SaveRole`，**离线走 `Repository::InsertMail`**）+ 竞技场每日排名奖励（跨天登录/tick 寄 80 钻石 + 20 竞技场奖章 + 20 徽章，然后把 `arena_daily` 写成今天/used=0，天然幂等）+ 世界首领赛季结算（清榜**之前**给 `damage > 0 && !claimed` 的角色寄 `reward_gold`）+ `GrantRewards` 新增 `20006 → role.badge` / `20041 → role.pvp_point`（星级宝箱与 `cs_mail_draw_all` 的 reputation 跟着改）| **真机**（跨天登录信封红点自己亮 → 详情「竞技场每日结算：排名 1996，战斗 4 场」+ `徽章*20;钻石*80;竞技场奖章*20` 三个图标 → 领取后钻石 9400→9480 / 徽章 700→720 / 奖章 80→100；真机打一场世界BOSS 不点宝箱 → 停服把 `end_time` 改成过去 → 冷启动 `mail delivered role=1 mail=9 source=nanm-season` + `board reset` → 领取 5000 金币，顶栏 7.19千→12.29千）+ 断言（vs 13h 三条、persistence 阶段 18 四条 / 19 两条）|
| `8b9e07f` | **M14 世界BOSS 勇气鼓舞**：`cs_nanm_buff` 0x3075 `{u8 tier}` → 0x3076 `{u8 tier, u8 status}`（**1 = 成功**）+ 成功时推 `sc_nanm_buff_sync` 0x3088 `{u16 percent}` + `role.nanm_buff_percent`（schema **v19**）+ `sc_nanm_open` 的 `+0x4a`（已鼓舞）/`+0x4c`（百分比）+ 伤害 `× (100+percent)/100` + 赛季翻篇清掉 | **真机**（对话框三张卡：金币 3000→+1%/徽章 100、钻石 98→+5%/徽章 1000、钻石 980→+30%/徽章 10000；买第 2 张后**对话框自己关**、卡片变 `已鼓舞 / 全体加攻 +5%`、结算 `造成伤害 1.09千`（= 1042×105/100）、金币 109；冷启动后仍 `已鼓舞 / +5%`；库 `nanm_buff_percent 5`）+ 断言（vs 19b 四条、persistence 阶段 20 四条，后者用**同种子**验证 ×1.30、并用 tick 翻篇写回 `end_time` 钉住重启不再二次翻篇）|
| `97ebb78` | **M15 新签到切片 1–2**：`cs_dSign_info` 0x4206 → 0x4207（**无 status**，`u32 BirthDay/SevenConDays/HistroySignTotal` + 当月 `{startTime,signBitmap,signedDays,claimed}` + `TodaySignedMon/LastMonSignDate` + 月奖/抽奖/筹码槽）+ `cs_dSign_sign` 0x4208 → 0x4209（**status 1 = 成功**，2 = 「已经签到过」）+ `cs_dSign_reSign` 0x420A → 0x420B（`{u32 monthStartTime, u16 day}`，2 = 钻石不足、3 = 已经补签过，按当天 `price` 扣钻）+ `p_rewardValue` 真布局（type 1/2/3 = 金币/钻石/徽章，**type 7 = u32 高 16 位道具 id、低 16 位数量**）+ `daily_sign`（schema **v20**，一行一个本地 YYYYMMDD）+ `xml/sign` 31 行载入 | **真机**（主城 `签到` `(692,466)` → `2026-11` 日历 + `累计签到: 0天`；点 10 号卡 → 服务端 `0x4208 out=12B` + 钻石 `9382→14382`；关掉再开变「已签」+ `累计签到: 1天`；再点回 status 2「已经签到过」；点 9 号卡补签 →「消耗200钻石」→ 继续 → 钻石 `14382→14182`、`20072 +10000`，重开 9 号「已签」+ `累计签到: 2天`）+ 断言（vs 步骤 21/21b 九条、persistence 阶段 21/22 八条）|
| `9a166d1` | **M16 任务切片 1**：`cs_task_get_info` 0x4E87 → 0x4E88 六段（main/daily/achievement/union/**wor**/**positive**，每段 `u16 count` + `n × {u32 taskId, u8 status, u32 value}`）+ `cs_task_operate` 0x4E89 `{u8 op, u32 taskId}` → 0x4E8A `{u8 type, u32 taskId, u8 status, u16 n, n × p_rewardValue}`+ `xml/task` 308 行（condition 只认 `300` 等级 / `104` 通关整章，其余留桩）+ schema **v22**（`task` 表只存已领的行，`status` 4 = 已领取）+ 状态枚举修正（**2 进行中 / 3 可提交=可领取 / 4 已完成=已领取**，1 = 可接受、0 非法；第一版按 1 = 可领取 写完在真机上是反的）+ `PKQ_TASK_PROBE`（`cycle`/`lite`）探针 | **真机**（主城 `任务` (829,466) → `个人成就` (776,532)：205 条全来自 `xml/task`；`战无不胜6` 的 `领取` (883,807) → `task operate task=20090 type=3 claim diamond=500` → 弹「获得钻石*500」、卡片变绿字**「已领取」**、顶栏 14682→15182、库 `task=(1,20090,4,1)`；`每日任务` 页 76 条 + 活跃值宝箱）+ 断言（vs 步骤 22a–22d 四条、persistence 阶段 27 三条）|
| `29e1a48` | **M15 新签到切片 3**：`cs_dSign_get_sevenReward` 0x420C → 0x420D（`u8 status` + `u16 n` + `n × p_rewardValue`，**没有 chips**；连签 `streak/7` 决定还能领几次，`dsign_progress.seven_claimed/seven_streak` 记周期、断签自动清零）+ `cs_dSign_get_monReward` 0x420E → 0x420F（status 2/3/4 = 已经领取 / 没有该月信息 / 签到天数不足最低奖励；每个本地月一次，门槛当月已签 ≥ 2 天，发 `<rewardmouth>` 的三件碎片）+ `cs_dSign_mark_mon` 0x4210 → 0x4211（一天一次，status 2 弹「已经签到过」）+ schema **v21**（`dsign_progress` / `dsign_month`）+ `sc_dSign_info` 补 `monthRewardClaimed` 与当月 `<rewardmouth>` 图标数组；**修掉 `p_rewardValue` 的 6/7 误用**（6 = 道具、7 = 精灵，道具按 7 发时面板只有「获得 *1」+ 空格子） | **真机**（月奖 `领取` → `0x420e out=18B` → 三条「获得 百变怪碎片*1 / 珍珠兽碎片*1 / 珍珠兽碎片*1」，再点回 status 2；7 天箱/喂养的按钮在本 CCB 里被盖住，用 `tools/frida_dsign_box.py` 调 `cs_*`：`0x420c out=18B` → 三条带名字的礼盒、`0x4211` status 1→2 弹「已经签到过」）+ 断言（vs 步骤 21c 四条、persistence 阶段 23–26 十条）|
| `dcba87e` | **M16 任务切片 2 活跃度宝箱**：`xml/task_box` 只是三张贴图（close/open/empty），奖励来自 `xml/task` **70001–70020**（`name=宝箱1..5`、`display=0`、条件 `2222` 活跃度，每 5 行一个等级段，`updateTaskBoxStatus @0x18200c0` 按等级 ≤24/25–44/45–59/60+ 选段）；**点盒子不发命令**（`onMenu1Click..5Click` → `TK_LayerRewardMore::createTaskBox(rewards, status浮点, taskId@+0x260)`），预览里的「领取」才是 `cs_task_operate(2, taskId)`（`onCommitClicked @0x1d34158`）→ 零新命令；条件 `2222` = 背包 `xml/item` **20038**（Name 活跃度，`ItemManager::getItemEntityCount` 就是面板上那个「活跃值」）+ 日常条件 `2011`（今日 `arena_daily.used`，四行 40021/40035/40049/40067 共 70 活跃度）+ **每日重置**（schema **v23**：`task.day`，type 2 的领取过夜即失效，type 3 永久）| **真机**（`item 20038=90` 播种 → 冷启动 → `任务` (829,466) → `每日任务` (537,528)：`活跃值: 90`、第 1/2 个盒子是打开的宝箱、3/4/5 关闭；点盒子 1 (248,1690) → 「当前活跃度宝箱」预览 `钻石*200 / 金币*100.00千 / 体力药剂(小)*5` → `领取` (505,1375) → `task operate task=70001 type=2 claim value=40 box=1` + `0x277D/0x277F` → 飘「获得金币*100000」「获得体力药剂(小)*5」、顶栏 `2.23千→114.40千`、`15182→15382`、**盒子 1 当场变空**、盒子 2 仍开；再点盒子 1 只弹灰按钮「已领…」且服务端零收包；库 `task=(1,70001,4,40,20261111)`）+ 断言（vs 步骤 22e/22f 两条、persistence 阶段 28 三条，含跨天重置与 SIGKILL）|
| `b53ab93` | **M16 任务切片 3 日常计数器**：`role_daily(role_id, day, key, value)`（schema **v24**，只存当天，跨天读 0 → 日常卡自己重生）+ 条件 `131` 购买 N 次体力（`cs_role_buy_energy` 每次加 `count`）/ `145` 消耗 N 钻（买体力 / 道馆买次数 / 钻石商店 / 补签 / 勇气鼓舞 五个出口各记一笔）+ `World::PushItems` 按 `GrantedRewards::new_items` 把成组道具的同步拆成 **0x2975 sc_item_new**（新堆）/ **0x2976 sc_item_update**（已有堆只改数量）| **真机**（补签 2000 钻 → `role_daily=(20261111,2,2000)` → 冷启动后 `每日任务` 前排四张「消耗1000钻 / 可提交」→ 点 `可提交` → `task operate task=40015 claim value=1000 diamond=1000` → 连领后活跃值 200、盒子 2–5 全开；再领一张活跃值 255、只推 `0x2976 out=14B`；frida 读背包数组 17 项无重复指针、`getItemEntityCount(20038)=255` = 库） + 断言（vs 步骤 22g/22h、persistence 阶段 29）|
| `eda89c7` | **M16 任务切片 4 世界首领时段**：条件 `3004`（12:30–13:30）/ `3003`（20:00–21:00），`OnNanmFight` 用 `LocalMinuteOfDay` 判半开窗口 `[start,end)`，命中才写 `role_daily(key=3/4)`，行只把计数器读回来；`PKQ_DAILY_CLOCK=HH:MM` 只钉时分（日期照旧来自宿主时钟），非法值打一行警告后退回真实时钟。8 行 = 40019/40020/40033/40034/40047/40048/40065/40066，共活跃度 65 + 400 万金币 | **真机**（`PKQ_DAILY_CLOCK=12:45` 冷启动 → 世界BOSS `挑战` → `nanm noon-window challenge role=1 day=20261111 minute=765` → `role_daily=(20261111,3,1)` → 冷启动客户端 → `任务`/`每日任务` 前排四张「12：30～13：30挑战一次世界首领 / 可提交」→ 逐个领取 → 卡片「已完成」、顶栏 `114.51千→2.11百万`、`活跃值: 320`、`item 20038=320`、`task` 四行 `(4,1,20261111)`；最后 `pkill` + 干净 env 冷启动复验 320）+ 断言（vs 22i、persistence 阶段 30 六条）|
| `e5b440c` | **M16 任务切片 5 任务变化推送**：`sc_task_notify_change` **0x4E8C**（`u8 type, u16 n, n×{u32 id,u8 status,u32 value}, u16 removed, removed×u32 id`，type 客户端读了就丢）+ `World::PushTaskChange` 在五个日常计数器出口（世界首领时段 / 竞技场 / 买体力 131+145 / 钻石出口 145 / 领取后 20 个宝箱行）各推一帧，按 `task_info_sent` 门控；顺带修 `RecordTaskClaim`：日常行隔天重领必须重写 `task.day`（否则 `EvaluateTask` 一直当可领，**每天无限领**）| **真机**（`PKQ_DAILY_CLOCK=12:45` 冷启动 → 世界BOSS 打一场 → `push cmd=0x4e8c out=41B`（四行 `3004`）→ **不冷启动**直接开 `任务`/`每日任务`，四张「12：30～13：30挑战一次世界首领」全是 `可提交`（这一轮以前必须重登才看得到）→ 领 40065 → 卡片当场「已完成」、金币 `2.11百万→2.61百万`、`push cmd=0x4e8c out=185B`（20 个宝箱行）→ 关掉重开面板 `活跃值: 330`、盒子 1 仍是空箱）+ 断言（vs 22j、persistence 阶段 31 四条 + 阶段 28 追加的重领断言）|
| `2e93780` | **客户端运行时自建 UI（最小验证）**：`tools/frida_overlay_probe.py` —— `CCLabelTTF::create` + `CCNode::addChild(running scene, z=9999, tag=0x504B51)`，再从**场景树**读回字符串验证（`seen == requested`、`same_object == True`）；`--remove` 按 tag drain 拆除。踩出三条硬约束：① 必须在 `Interceptor.onEnter` 里**同步**执行（脚本顶层或 `setImmediate` 都会 `ClassNotFoundException: org.cocos2dx.lib.Cocos2dxBitmap` → abort，Frida 自建线程的 `FindClass` 走 boot classpath）；② 中文用客户端自带 `hyxzyj.ttf`，系统字体名不可靠；③ Frida 16.x 的 `bool` 形参要传 `0/1`（`true` 抛 `expected an integer`）| **真机**（`开发面板 1354 条命令` 渲染在 design `y=900`，中文正常；`--remove` 连拆 3 个自建 label，pid 不变、树干净）+ 全量基线全绿（未动服务端代码） |
| `2108762` | **客户端代码还原流水线**：`ghidra-scripts/DecompileAll.java`（批量反编译 + reference-manager 调用图）+ `tools/elf_symbol_sizes.py`（ELF `st_size`，反编译的硬边界）+ `tools/decompile_index.py`（mangled→demangled，91,995 条表，未命中 0）+ `reverse/CODE_MAP.md`。实测 **246 ms/函数**，`TK_GerManager` 121 个函数 4 线程 10 s，全库 88,395 个 ≈5.8 CPU 小时 / 约 0.6 GB | **反编译验证**（`cs_ger_intelligence_up_preview` = `0x2902` in 单个 `u64` gerUID、期望应答 `0x2903`；`TK_GerManager` 全类 121 个函数 0 失败、mangled token 未命中 0）+ 全量基线仍全绿（未动服务端） |
基线（每次提交前都跑过，全绿）：`cmake --build` / `--self-test` / `ctest 1/1` /
`python3 tools/vertical_slice.py <port> <account>`（**218 条断言 ×2**）+
`python3 tools/persistence_check.py`（**166 条断言**）。`vertical_slice` 必须
**同一个 db 连跑两遍全绿**（榜单持久化后不允许“假设空榜”；这条之前是假的，
`f79c1ca` 修完才成立）；`persistence_check` 自起自停、每次清库。

> **M7 = 持久化**：规格 `M7_PERSISTENCE.md`（目标 / 差距 P0-P2 / 八条验收矩阵）。
> 已落地：榜单与赛季、战斗结果立即存档、背包/能量/最高关卡的验收断言、
> **P0-2 schema 迁移**（`user_version` + 分步 `Migrate()`，v2 加了
> `role.energy_updated_at`，阶段 6 验收）、**P0-3 离线能量恢复**
> （`RegenerateEnergy` 在线/登录/扣能量三处共用，阶段 7 验收）。
> **M7 已收口**：P0-1/2/3 + P1-2 + P2 全部落地，验收矩阵 1–6、8 全绿
> （阶段 1–9，32 条断言）。P1-1 定性为“客户端只有一份 `TK_EventLastReport`，
> 「前回战报」是上一场战斗的战报，不是赛季留档” → 不需要实现。
> **M8 = 副本与章节链**：规格 `M8_DUNGEONS.md`。切片 1 已落地
> （`cs_battle_progress` 按 `PM_AbsolvedInterface` 的真实三段列表重写——
> 之前那个布局是错的，副本界面从 M1 起就是乱码）；切片 2 已落地
> （星级按剩余血量算、`stage_clear` 表 schema v4、perfect 列表 + `totalScore`、
> 敌人改成 `chapter_<id>` 里的副本刷新）；切片 3 已落地（**以副本为单位**：
> `DungeonProto` 967 个、接链校验 `activeneedpass`/`activeneedlevel`、
> `cs_battle_info` 按 `PM_BattleInfo` 真布局、星级改存 `dungeon_clear` schema v5、
> 能量按副本 `costenergy` 扣）；切片 4 已落地（**星级宝箱**：原计划的「首通奖励」
> 被反编译推翻——客户端是手动点箱子的 `cs_battle_star_reward`，奖励表在
> `chapterpage1` + `chapterreward`，已领位图落 `chapter_reward` schema v6）；
> 切片 5 已落地（**章节 boss 宝箱**：`boss_reward` 表 100 条，
> `cs_battle_obtain_boss_reward` 0x27F1，`hasBossReward` 红点，schema v7）；
> 切片 6 已落地（**每日次数**：`maxtimes` 上限、`restTimes`/`resetTimes`、
> status 2、`dungeon_attempt` schema v8；**付费重置** 0x27EB，1000 金币）。
> 切片 7 已落地（**特殊副本**：`chapter_special.xml` 39 行、`cs_battle_elite`
> 列表/get/refresh、挑战复用 `cs_battle_challenge`，type = specialType）。
> 切片 8 已落地（**页 id**：`chapterlist2`/`chapterlist3` 载入，`type` = 1/2/4，
> 每页一条前沿；切片 1–7 把恒为 0 的章节 `type` 当页 id 发，真机会空）。
> 切片 9 已落地（**扫荡**：0x27E6/0x27E7、`p_reward` 格式、3 星门槛）。
> 切片 10/11 已落地：status 0 在客户端**没有分支**（返回 null，包体被丢弃），
> 真正开战的是 **status 1**（`sc_fight_request` mode 0 + `sc_fight_reward` +
> `sc_fight_sore`）；真机未验。
> M9 切片 1 已落地：买体力（0x2779→0x277A、`role_buyenergy` 价格曲线、schema v9）。
> M9 切片 2 已落地：商店（0x29D0→0x29D1、0x29CD→0x29CE、`shop_purchase` schema v10，
> `MoneyType` 已钉死：1 钻石 / 2 金币 / 3 徽章 / 4 积分 / 6 公会货币 / 9 奥义结晶 /
> 10 荣誉 / 11 竞技场奖章 / 12 砸蛋积分 / 13 飞行石 / 14 修行积分 / 15 精灵印记 /
> 16 联盟金币；服务端只建模了 1/2，其余回 status 6）。
> M10 切片 1–2 已落地：邮件（`cs_mail_unread_num` 0x2C9C / `cs_mail_info` 0x2C89 /
> `cs_mail_draw_reward` 0x2C8E / `cs_mail_draw_all` 0x2CB6 / `cs_mail_delete` 0x2C90，
> `mail` 表 schema v11）。`sMailCell` 的线上布局从 `TK_MailsOperator::insert
> @0x1d8b48c` 逐字段解出；**tid 0 = 无模板**，客户端用固定标题「系统信息」+ 服务端
> 自带正文渲染，真机已确认（含 `获得:` 段与图标）。批量领取回的是 `p_reward` 块
> （`TK_RewardData::init`：coin/roleExp/gerExp/gold/reputation + 两张表），和
> `PM_RewardInfo` 同一格式，服务端只有一份 `WriteRewardInfo`。
> 规格与缺口见 `M10_MAIL.md`。
> **M10 切片 3（线上产出渠道）已落地并真机验**：`World::DeliverMail` 是唯一入口
> （已加载走 `Role::AddMail`，**离线走 `Repository::InsertMail`**），两个产出方：
> 竞技场每日排名奖励（跨天登录/tick 时把 80 钻石 + 20 竞技场奖章 + 20 徽章寄到
> 分类 1，然后把 `arena_daily` 写成今天/used=0，天然幂等）与 世界首领赛季结算
> （清榜**之前**给 `damage > 0 && !claimed` 的角色寄 `reward_gold`）。`GrantRewards`
> 新增 `20006 → role.badge` / `20041 → role.pvp_point`，否则邮件根本发不了这两个
> 货币；星级宝箱与 `cs_mail_draw_all` 的 reputation 字段跟着改。
> 下一步：**邮件线上产出渠道已收口**，剩下 转生（打开道馆 11–16 章）/ 13.4 免费挑战 /
> 充值 / 动作流 / 其余货币渠道。

**批 4（自建模块）已交付三个（2026-11-13，schema v32）**：
① **家园主城** `cs_home_info` 0x5141 / `cs_home_build` 0x5143（`M21_HOMELAND.md`，真机
`商店 LV.0 → LV.1`）；② **家园种植** `cs_homestead_get_info` 0x4eed → 0x4eee、
`cs_homestead_seeding` 0x4ef7 → 0x4ef8、`cs_homestead_harvest` 0x4ef5 → 0x4ef6、
`cs_homestead_uproot_seed` 0x4ef3 → 0x4ef4，加上**切片 2** 的
`cs_homestead_addenergy` 0x4eff → 0x4f00、`cs_homestead_get_log` 0x4f02 → 0x4f03
（`M22_HOMELAND_FARM.md`，schema v30 没动）。种植的**六个要点**：
(a) 三个动作的回复都是**单行 24 字节**（`u8 number` + `u16 seed, u32 end, u32 harvest,
u32 addEnergy, u32 addEnergyStop, u8 productTimes, u32 start`），`updateMachineWithSerBuffer`
`@0x16f7314` 只读一台、没有 count；只有 0x4eee 是「角色名 + 10 字段 + u16 n + n 行」；
(b) `PM_HomeSteadMachine` 的 vtable 槽 +0x48 才是读函数（`update @0x13f8bd8`），
文件里 vtable 全是 0，要用 `.rela.dyn` 的 addend 反查（`addend+0x100000` = Ghidra 地址）；
(c) 0x4eee **只有活着的家园场景才会解析**（`registerResponseObject(0x4eee, this+0x80)` 的
vtable 槽，`onServerMsgRecv @0x13f1978` 的 switch 里没有它）；主城按 `[ info ]` 只会
看到服务端回 185B，面板不会解码。**2026-11-13 已进场景补验**：主城入口是 805 种植园
建筑（不是 401 图标），灰掉是 `homeland_build` type 2 = 0，升到 1 后亮起；
静默 0x3d55、修正 `farm.json` 的 handler 偏移后六条回包全部 `--expect` PASS
（`M22` §4.2 / §5.3）；
(d) `xml/homeland` 的 `ripeTime` 全表是 0，成熟时长（120s）与产量（≤等级的 `Product` 行）
都是服务端取值；
(e) **信息块第一个 u8（+0x20）是 `energyTimes`，不是角色等级**：
`getEnergyTimes`/`setEnergyTimes` 动的就是字节 +0x20，`updateHomeLandBaseInfo` 把它和
`matingTimes` 并排印在金币/声望上方，信息块里**根本没有等级字段**。切片 1 写的是
`min(level,255)`，真机上等于把「剩余加能量次数」显示成 50；
(f) **`addEnergy` 是收获加成百分比，不是加速**：机器信息面板把它 `sprintf("%d%%")`，
并把 `base + (… + addEnergy) * base / 100` 折进产量；`addEnergyStop` 是**冷却结束时间**
（`canAddEnergy` 要求 `addEnergyStop < now`），没有任何地方拿它去减 `endSecond`。
唯一用得上「加速」语义的地方是 `addEnergyStop` 这个名字，别被骗。
③ **龙穴**（`M23_DRAGON.md`）：查询 `cs_carlos_relic_info` 0x3a0f → 0x3a10、
`cs_carlos_relic_war_base_info` 0x3a11 → 0x3a12（schema **v31** `dragon`）；
写操作 `cs_carlos_relic_sign` 0x3a0d → 0x3a0e、`cs_carlos_relic_attack` 0x3a18 → 0x3a19、
`cs_carlos_relic_open_reward_box` 0x3a1c → 0x3a1d、`cs_carlos_relic_buy` 0x3a1f → 0x3a20、
`cs_carlos_relic_unrequest` 0x3a21 → 0x3a22（schema **v32** `dragon_island`，
**报名 → 打 → 开箱**闭环已通）。龙穴的**六个要点**：
(a) 报名页的三段（宝箱名 / 金币价 / 可否开）是**并行数组**，不是逐行；而且星级字节
在读名字**之前**只读一次，所以三行同色（`setData` 只画前 3 行，表里却有 5 个箱子）；
(b) 战场页的岛屿 **`targID` 只能是 1..6**（5 普通槽 + 6 大 boss；`PM_LayerDragonMain::init`
用 `targID-1` 索引 layer+0x348 的 5 个 CCB 槽/0x370 的 5 个进度条，`targID==6` 走大
boss 分支），旧发 `100+nature` 正是面板崩因（A15 已改）；`natureType` 1..20 是模板键
（`dragonmine` 20 行），只用于取名字/图标，NPC 1001..1004 行不进 catalog；
(c) 飞机列表可以发 0 行：构造函数已 new 了「我的飞机」（manager+0x140），
`PM_NodeSmallBossPoint::setData` 的 `getMyPlayer()` 不会空指针；
(d) **每次场景加载都会发这两条**（`TK_SceneLoading::initDataOnFrame`）；面板入口在
`时空要塞(0x2c4) → 巨龙遗迹 → 进入战场`（`PM_LayerUnionPlaneSign::onDragonClick` /
`onStartMatchClick` → 0x3a23），A15 已真机打开渲染（`M23` §7），主城本身没有龙穴节点；
(e) 岛屿行有**两种长度**：战场帧 `PM_Dragon_island::update` 29B（以 `u32 targID` 开头），
攻击帧 `updatePart @0x13692xx` **25B 没有 targID**（攻击帧自己先读 id 去查岛）。
发成 29B 不报错，只让后面的 `p_reward` 整体错位 4 字节（实测 `islandState` = targID 120）；
(f) 血池是**全场共享**的，所以它单独一张 `dragon_island(targ_id, max_hp, now_hp)`，
不进 `SaveRole` 事务；宝箱的 0x3a1d 只由 `PM_LayerDragonReward` 解析（面板没开就没人接），
0x3a22 内联在 `PM_DragonManager::onServerMsgRecv`（x1 不是 `SerBuffer*`）——
**这两条在真机上截不到帧**，只能靠服务端日志 + 库。0x3a22 的绿字
`您离开了巨龙遗迹的队列！` 说明客户端管这玩法叫「巨龙遗迹」。

**M24 切片 2（公会落库 + 飞机状态机，2026-11-13，schema v34）**：规格
`M24_GUILD_PLANE.md` §8，断言 vs 28r–28w、pc 阶段 42/43。

- **公会**：`guild` / `guild_member` 两张世界级表（v33），`Role::guild_id` 只是缓存，
  World 的 `guild_of_role_` 是真相。七条命令真实现：`0x3405` 探测（现在会走
  `noUnion==0` 分支）、`0x3409` 报价（100000 金币 / 300 钻石）、`0x33fb` 创建
  （`u8 status` + 整行 + `u32`）、`0x33f9` 列表（`u8 type, u8 isListEnd, u16 n` +
  `PM_FamilySummary`）、`0x33fd` 加入（`status 0 + flag 1`）、`0x340b` 退出/解散、
  `0x3445` 成员页（`u32` 回显 + `u16 n` + `PM_FamilyMember`）。
- **单机语义**：没有第二个会长可以同意入会，`0x33fd` 直接入会；房主退出 = 解散
  （`DeleteGuild` 连成员删）。客户端只会把列表那行标成「已申请」，下次 `0x3405` 就是成员。
- **飞机**：schema v34 `karos(role_id, day, battles_used, bought, sign, attack, damage,
  mine, mine_until)`；`0x39d1` 报名（`u8 status, u32 剩余次数`，0 成功 / 5 已报名 /
  6 没次数）、`0x39e8` 打矿（`u8 status` + `u16 矿 id` + `structDatas`；防守方是
  `xml/mineisland/mineresource` 的 tier 决定等级的 NPC，赢则占矿 60s 并按伤害付金币）、
  `0x39ff` 取消报名（`u8`，之后 `0x39e8` 回 3）。`0x39d7` 现在读真计数器。
- **三个容易再犯的点**：(a) `sc_carlos_sign` 0x39d2 有**两个接收者**（manager 读 u8+u32，
  `PM_LayerKarosSign` 只读 u8），少写那个 u32 就少 4 字节；(b) `0x39e9` 只有
  `(status-1) < 2` 才读战斗块，其余只弹文字，所以拒绝路径只花 1 字节；(c) 公会名
  `Write(name, strlen)` 在客户端是**带 u16 长度前缀**的 `SerBuffer::Write`，服务端按
  `ReadString` 解，别当裸字节读。
- **矿没有共享表**：矿的占有者是「另一个玩家的飞机」，单机服没有第二个人，
  所以矿位只存在角色自己的 `karos.mine`；`0x39e0` 的玩家表恒空。

**M24 切片 3（飞机战场真机渲染，2026-11-13，schema 不变）**：规格 `M24` §9，
断言 vs 28w–28z、pc 阶段 43；截图 `artifacts/karos_war_20261113.png`。

- `cs_carlos_war_base_info` 0x39df → 0x39e0 的 **status 1 就是开图开关**：
  `PM_KarosManager::sc_carlos_war_base_info` 置 `isInWar`，0.5 s 后 `toShowTip`
  建 `PM_LayerKarosOpen`，那层发 0x39e4、收 0x39e5 就 `PM_LayerKarosMain::create()`。
  所以 status 必须绑 `karos.sign`（`TK_SceneLoading` 每次加载都发 0x39df，
  无脑回 1 会每次切场景都弹「进战场」）。
- **矿 id 只能 1..5**：`getMineTempleteBy` 查的是 `xml/item/megamine.xml`（只有 5 行），
  查不到返回 0 而 `PM_NodeResoucePoint::setData` 不判空 → 空指针。切片 2 用的
  `xml/mineisland/mineresource` 是 **矿岛玩法**的表，和飞机无关。
- **坐标必须非负**：`PM_Carlos_Mine::update` 用无符号除 10（`umull`+`lsr #35`+`strh`），
  再被 `(short)` 取值摆节点，±260 的设计坐标过不去。服务端自定布局
  `kKarosMineSpots`（(120,380)…(360,160)，地图单位 ×10）。
- **0x39d8 的 u32 列表是买价不是矿**：它填 `PM_KarosManager+0x100`，
  `getNeedGold(idx)` 拿它跟钻石比价；切片 2 把矿 id 当价格发，真机买次数面板
  显示「2 钻」。现在发 100/200/300 钻石阶梯，`0x39d5` 按同一张表扣钱并 +1 挑战。
  `winNeedRes` 是 HUD「资源：x/y」的分母（原来发 0，真机恒 `0/0`）。
- 工具：`tools/frida_goto_plane.py`（`PM_FunctionManager::goFunction(0x2c4)` 开飞机页）、
  `tools/frida_karos_send.py`（客户端里发任意 karos 帧）。进战场的两条真路径见
  `M24` §9.4，真机「进入战场」按钮点不动。
- 还没做：`0x3a08` 飞机技能、`0x39d3` 升级飞机（`0x39e6`/`mine_detail`/`0x39ec`
  已在切片 4–5 落地，见下节）。

**M24 切片 5（资源条会涨 + 自动落地，2026-11-14，schema 不变）**：规格 `M24` §11，
断言 vs 28z/28z'''/28z''''、pc 阶段 43；截图 `artifacts/karos_plane_fly_20261114.png`
（空中）、`artifacts/karos_hud_gas_20261114.png`（`资源：650/3000`）。

- **资源条不动的真因**：`PM_LayerKarosMain::tikctime` 只是把 `PM_Carlos_Mine::getAGas()`
  求和画上去，飞机停在矿上之后客户端**一条命令都不发**（`0x39ea` 是
  `PM_LayerKarosRab::onRabClick` 的点击，切片 4 写的「3 s 轮询」是错的；心跳 0x271d 要
  10 s，而且 `QueuePush` 只有下一个请求回来才冲刷）。所以 `0x39ec` 必须服务端按秒推——
  这是本仓库第一个**异步**推送：`World::AttachTimedPush(session, writer)`，写帧走每条连接
  那把 `write_lock`，`WriteTimed()` 用 `MSG_DONTWAIT`（对端不读就丢这一帧，绝不卡世界 tick）。
- **0x39ec 必须发整张盘**：`sc_carlos_update @0x14126b0` 开头就是
  `CCArray::removeAllObjects(+0x128)` / `(+0x130)`，只发跟自己有关的那一行等于把其余矿
  从 manager 数组里摘掉。现在统一走 `World::KarosUpdateBody()`：我 + 五座矿。
- **到点自己落地**：`KarosArriveIfDue()` 原来只被 0x39e2/0x39ea 调，战场 30 分钟窗口一过
  客户端 tick 就停、0x39e2 永远不来（真机就是这样卡住一晚）。现在采集 tick 每秒自己补一次。
- 判据：真机 `[world] karos collect push ... gas=500 ... 2950 ... expired=1`，
  `tools/frida_karos_mines.py` 读 manager 得 `owner=1 aGas=500`，
  截图 `资源：0/3000 → 650/3000 → 0/3000`。

**M24 切片 6（公会创建原面板真机闭环，2026-11-15，schema 不变）**：规格 `M24` §12，
断言 vs 28r+（钻石 −300）；截图 `artifacts/guild_create_20261115.png`（`公会大厅`）。
主城 `公会` → `创建公会` → 输入 `pkqunion` → `创建`：日志
`family create role=1 guild=1 name=pkqunion pay=diamond` + `cmd=0x33fb in=11B -> out=164B`，
库 `guild`/`guild_member` 各一行，钻石 `18382 → 18082`，客户端自己切到 `公会大厅`
（`成员：1/20`）；冷启动 + 服务端重启后 `0x3405` 直接回 `noUnion=0`，点公会就进大厅。
**服务端零改动**：卡点一是 SDK 的红包原生浮层盖住弹窗中央（点它会拉起用户中心
webview，回来之后会话发包静默，工具 `tools/frida_hide_sdk_popup.py`），
二是 `PKQTEST` 里的 `test` 命中客户端 `xml/dirtyword_new.xb`（292,393 词）
→ `20000094`「名字含有敏感字符」。坐标与取证步骤全在 `M24` §12。

**批 5 切片 5（飞机赛季排行榜，2026-11-15，schema v35 不变）**：批 5 的最后一项
`排行榜` 先在客户端侧定性——这个 APK **没有全局排行榜面板**（主城 CCB 只有
`onBreakUpRankListClick`，`xml/functions` 82 项里没有排行；宝典/竞技场/世界BOSS/
飞机各带各的榜），所以选原 UI 里真实存在且入口可达的那张：飞机战场赛季榜
`PM_LayerKarosRank`（`gui_megawar_rank.ccbi`）。`cs_carlos_rank_list 0x3a01`（`u8 season`
1 本赛季 / 2 上赛季）→ `0x3a02`：`u8 status, u8 season, u32 年, u32 季, u16 n,
n × PM_Carlos_RankData, 自己一行`；行是 14 字段（`roleID/name/isMale/head/roleTitle/
level/score u64/win/fail/equal/rank/serverID/planeType/vip`）。榜单 = `karos` 表里
`sign != 0` 的行，积分 = 累计 `damage`，并列按 role id；上赛季不落库，回空榜 + 自己
0 分（客户端自己的「没有上个赛季的数据哦！」）。真机：打一场飞机（`win=1
damage=1143`）→ 原面板 `排名：1 / 积分：1143 / [1区-1] / 飞机图标`，`上赛历` 空态；
工具 `tools/frida_open_karos_rank.py`（`--season 2` 看空态）。vs **256 ×2**
（新增 31a/31b）/ pc **182**（新增阶段 46：SIGKILL 前后名次/积分一致）。规格
`M26_RANK.md`。

**批 5 切片 4（世界聊天 L2：客户端原面板，2026-11-15，schema v35 不变）**：
`0x3141` 的广播改成**只推新行**（`n=1`），`0x3140` 仍回整环——客户端的
`sc_talk_recent_list` 只 append 不去重，推整环会在原面板里出现重复行（vs 29b 现在
断言 `len(delivered) == 1`）。行的 11 个字段按 getter 偏移重新钉死：**第二个
string 是 `message`**（不是 familyName），`roleTitle/familyTitle` 在 +0x30/+0x44，
`head/isMail/vip` 在 +0x50/+0x54/+0x55；`obj_chat_unit1/2.ccbi` 没有 `m_pTitle`，
所以两个 title 都发 `0xFF`（`getTitleByID(0)` 会返回模板，`onResetWnd` 解引用
空 `m_pTitle` 直接崩）。客户端原面板由 `tools/frida_open_world_chat.py` 收编：
造 `PM_TalkDataSource` + 用 mmap thunk 绕开 ctor 里 null 的 `{8,1}` 注册，
`createWorldMsgPanel` 挂到场景；COW string 没有结尾 0，工具换成 malloc 静态串
（refcount=-1）并把面板裁到最新一行重建（这个 build 建第二行 `PM_NodeMsgUnit`
会 SIGSEGV）。真机：headless 账号发 `hello from the original world panel` →
`[world] talk broadcast channel=1 rows=1` → 原 `PM_LayerMsgPanel` 画出头像/
`chatL2demo`/正文/时间，截图 `artifacts/chat_panel_world_20261115.png`；再发
`beta line 222` 只保留最新行、客户端不崩。vs **254 ×2** / pc **181**（阶段 45：
SIGKILL 后环为空、下一句是唯一行）。规格 `M25_CHAT.md`；遗留：多行面板第二行
CCB 重建仍会崩溃，当前只显示最新一行。

**批 5 切片 3（好友送体力，2026-11-15，schema v35）**：`cs_friend_get_list 0x2db5`
（`u8 type` → `0x2db6` 22 字段行 + 两个计数）、`cs_friend_send_energy 0x2ddd`
（`u32 roleID` → `0x2dde status 1`）、`cs_friend_give_energy 0x2de0`
（`u16 n + n×u32` → `0x2de1 status 0`）、一键 `0x2de3/0x2de5`（后者回 `0x2de6`）、
推送 `0x2ddf`。「好友」= 库里每一条别的 role 行（照抄竞技场），所以**不做**加/删/申请/
搜索；今天的 `sent/pending` 存新表 `friend_energy`（v35），次数走 `role_daily` 的
key 6/7。**领取不改 `sent`**（否则送过你的人永远反送不了）、**领取不受挂机上限限制**
（+5 可溢出，新角色出生就是满体力）。客户端在**加载阶段**就发 0x2db5
（`TK_SceneLoading::initDataOnFrame`），真机日志 `friend list type=1 role=1 rows=49
claimed=0` + `out=4102B`；原面板这个 build 没有入口节点，新工具
`tools/frida_open_friend.py` 直接 `PM_LayerFriend::create(true)` 挂到场景上，
截图 `artifacts/friend_real_panel_20261115.png`（`数量：49/30` + 49 行头像/等级/战力）。
vs **254 ×2**（新增 30a–30e）/ pc **180**（新增阶段 44）。

**批 5 切片 2（世界聊天，2026-11-15，schema 不变）**：`cs_talk_world 0x3139`
（`u8 channel, string text` → `0x313a u8 status`）与 `cs_talk_recent_list 0x3140`
（`u8 channel` → **`0x3141`**）。**`0x3141` 既是历史回包也是广播帧**：一次发言后
服务端把整个环直接推给所有在线会话（tick 线程 `write_timed`，<100 ms，不靠下一次请求），
历史只在内存（`kTalkRingSize=20`，不落库）。真机：`[world] talk channel=1 role=1
len=26 ring=2` + `broadcast direct=1`，另一账号读环拿到
`vsh11106 pkqunion 'hello from the real client'`（121/121 字节）。vs **249 ×2**
（新增 29a–29d 四条：字段/公会标签/双账号互通/四个拒绝码）。
**客户端自己那张世界文字面板已在切片 4 收编**（2026-11-15）：气泡按钮（设备
`1010,1810`）开的是 `PM_LayerRoomChatMain`（语音房），`PM_TalkDataSource` 因此没被
实例化，`0x3141` 到了客户端会被无 handler 丢弃；切片 4 用
`tools/frida_open_world_chat.py` 自己造数据源并调 `createWorldMsgPanel`，见
`M25_CHAT.md`。细节与三个新坑（timed writer 收整帧、非递归锁、客服 webview
关不掉）见 `NEXT_STEP.md` 末节 + `tools/modules/chat.json`。

---

## 2. 开工三步（复制即用）

```bash
cd ~/pi-cwd/20261023/pkq/server
export PATH="$HOME/android-sdk/platform-tools:$PATH"

# ① 基线（全绿才动代码）
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
./build/pkq-server --port 12384 --db /tmp/vs.db >/tmp/vs.log 2>&1 &
python3 tools/vertical_slice.py 12384 vsi$RANDOM     # 末行应是 ALL CHECKS PASSED
python3 tools/persistence_check.py                   # 自己起/停服务端，重启后比状态

# ② 客户端（模拟器必须 swiftshader，Metal 黑屏）
$HOME/android-sdk/emulator/emulator -avd pkq -gpu swiftshader_indirect \
    -no-snapshot-save -no-audio &
adb wait-for-device && adb shell getprop sys.boot_completed   # 等到 1
bash tools/m5_launch.sh                                       # 看到 M5 PASS

# ③ 到世界BOSS（tap 坐标写死，直接抄）
adb shell input tap 930 2120   # “点击继续”
adb shell input tap 129 222    # 跳过引导
adb shell input tap 760 2150   # 试炼
adb shell input tap 540 340    # 试炼窟第一张卡：世界BOSS → 面板（挑战/自动挑战/当前排名）
```

三个硬约束：

- **屏幕休眠 = Frida 没反应**。手工跑探针前先 `adb shell dumpsys power | grep mWakefulness`，
  `m5_launch.sh` 已在安装前发 WAKEUP/MENU。
- **模拟器会自己死**（qemu 进程消失 → `adb: no devices`）。重跑 ② 第一行即可。
- 客户端是 `fix27`（md5 `64e87d88f2ceff93a39505c58d798c50`）。换 so 用
  `PKQ_CLIENT_SO=build/xxx.so bash tools/m5_launch.sh`。

---

## 3. `SerBuffer` 地址表（`libgame_fix20/26/27.so` 通用）

hook 这一层就能拿到任何一条命令的字段布局，不用读反编译。

```
ReadUINT8    0x1128d48      WriteUINT8    0x1128a74
ReadUINT16   0x1128d84      WriteUINT16   0x1128b08
ReadUINT32   0x1128ee0      WriteUINT32   0x1128ba4
ReadUINT64   0x1128f40      WriteUINT64   0x1128c40
ReadUINT128  0x1128fa0      WriteBegin    0x11289b0
ReadString   0x1128df8      WriteEnd      0x1128a40

PreReadUINT8/16/32/64  0x1129140 / 0x1129170 / 0x11291d0 / 0x1129220
PreReadString          0x1129074
```

> 注意：这些是**导出符号**（`objdump -T libgame_arm64.so`），地址与
> `HANDOFF_M6.md §7` 的 `ReadUINT128 @0x1128fa0` 一致，可放心交叉引用。
> `ParamListParser` 一族（0x1120a38 起）说明协议里还有参数列表格式，遇到再说。

---

## 4. 五条会当场坑死你的结论

| 结论 | 后果 |
|---|---|
| `0x3084` 必须带一个 `u64` | 空包会把栈残值写进 `+0x50`，面板显示 `485.45十亿/1.00百万` |
| `sc_item_bag (0x296A)` 前面**不能**有 `u8` | 前缀错位使 `count = 件数 << 8`，2 件必崩 |
| `WriteItemRecord` 必须是 **15 字段 / 38 字节** | 多写 10 字节会让下一条 uid 错位，`getItemTempleteByID` 拿到垃圾 |
| `slot` 语义：`<=0` 怪物槽（索引 `abs(slot)-1`）、`1..10` 玩家、`>10` 敌方 | 两个单位都写 10 → 敌方空 → 开战即结束 |
| `onResetWnd` **只在面板创建时跑一次** | 服务端回 `state=3` 不会出挑战按钮，靠 fix27 的分支重定向 |

另外两条别再试：**动作流不会改 HP**（客户端的改血 action logic 全是空 stub）；
**`sc_nanm_rank_sync` 一个字节都不读**，只重排文本。

---

## 5. 下一步（带判据）

**最新（2026-12-22）**：**B7 收尾完成（可验项已验，不可达项已留证）；M33/M30 代码提交 + 文档同步**：
`5a234da` 实现家园任务状态机（0x514B/0x514D/0x5150、0x514C pre-push、0x279F 结算）、
72专场 `PlanRandom72` 与合成协议修复（升星石 family 混 type、mega 基础精灵行、
mirror 模板星级/质量保持、Type-94/106 拆行、奖励精灵行序、0x28AC 全量队伍）；
`vertical_slice` **418 ×2**、`persistence_check` **266**（phase 63 重写）、
stub_report **259/997**、build/self-test/ctest 1/1 全绿、schema v52。arm64 原 UI：
M33 任务大厅/悬赏/状态机/魔藤/兑换通过，`cs_home_up_stage 0x5145` 不可达；103 全部
子面板通过；110 联系GM 原 UI 不可达（角色信息隐藏 `CCNode visible=0` + 聊天无 GM tab，
日志无 0x2794/0x2796）。规格 `M33_HOME_TASK_CIRRUS.md` / `M30_COMBINE.md` /
`M32_FEEDBACK.md`。下一步：B8 剩余协议桩只登记；新模块继续按“协议断言 + 持久化 +
一次 arm64 原 UI 验收”流程，入口不可达先做反编译+UI 树判定并留档。

**上一轮（2026-12-21）**：**M44 王者Boss折扣券信息已完成协议级 + 持久化断言 + arm64 原 UI 验收（无 schema 变更，仍 v52）**：
`cs_titleboss_discount_ticket_info 0x4895→0x4896` STUB 改为真实只读 handler，
读 `u32 selector` 并回 `u32 0 + u16 0 + u16 0`（8 字节空帧；客户端读取 scalar 与两组
折扣券行，当前无持有模型）。`vertical_slice` **412 ×2**、`persistence_check` **262**
（phase 74 跨 SIGKILL）、`stub_report` **258/998**。arm64 原 UI 点主城顶部充值入口
`(965,466)` 打开充值面板，实收 `0x4895 in=4B→0x4896 out=8B`，8 张充值卡均显示
「可用代金券：0」，截图 `artifacts/m44_titleboss_discount_tickets_20261221.png`。
规格 `M44_TITLEBOSS_DISCOUNT_TICKET_INFO.md`。下一步：继续按 `stub_report` 选低成本只读/写切片；
折扣券 active/cancel/read 与 B8 剩余 998 条桩只登记不批量实施。

**上一轮（2026-12-21）**：**M43 好友搜索已完成协议级 + 持久化断言 + arm64 原 UI 验收（无 schema 变更，仍 v52）**：
`cs_friend_explore 0x2DC8→0x2DC9` STUB 改为真实只读 handler，按 `parseExploreFriend` 输出
`u16 n + n 行`；按名字子串搜索其它持久化角色、排除自己、`canAdd=0`。
`vertical_slice` **411 ×2**、`persistence_check` **261**（phase 73 跨 SIGKILL）、`stub_report` **257/999**。
arm64 原 UI 在 `PM_LayerFriend`「添加好友」页搜索 `vsi2742` 实收 `0x2dc8 in=9B→0x2dc9 out=46B`，
原列表显示 `vsi2742 / 等级:3 / 战斗力:1.99千`，截图 `artifacts/m43_friend_explore_20261221.png`。
规格 `M43_FRIEND_EXPLORE.md`。下一步：继续按 `stub_report` 选低成本只读/写切片；好友 add/delete 与
B8 剩余 999 条桩只登记不批量实施。

**上一轮（2026-12-21）**：**M42 好友添加列表已完成协议级 + 持久化断言 + arm64 原 UI 验收（无 schema 变更，仍 v52）**：
`cs_friend_get_add_list 0x2DBA→0x2DBB` STUB 改为真实只读 handler，按客户端
`parseExploreFriend @0x1d7485c` 输出 `u16 n`（当前 0）+ 行结构；本服所有其它 role 已是好友故为空列表。
`vertical_slice` **410 ×2**、`persistence_check` **260**（phase 72 跨 SIGKILL）、`stub_report` **256/1000**。
arm64 原 UI 点 `PM_LayerFriend`「添加好友」标签实收 `0x2dba in=0B→0x2dbb out=2B`，空列表无崩溃，
截图 `artifacts/m42_friend_add_list_20261221.png`。规格 `M42_FRIEND_ADD_LIST.md`。下一步：继续按
`stub_report` 选低成本只读/写切片；好友 add/delete/explore 与 B8 剩余 1000 条桩只登记不批量实施。

**上一轮（2026-12-21）**：**M41 ItemManager 装备升/降装已完成协议级 + 持久化断言 + arm64 原 UI 验收（schema v52）**：
`0x2971/0x2972`（u64 gerID + u8 pos）与 `0x2973/0x2974`（u64 gerID + u8 pos + u64 itemUID + u64 oldGerID）
两条 STUB 改为真实 handler，状态码 1..5；新表 `item_equip` + `Role::equips` v51→v52（含旧库 3503@33 补种），
`PushBagRefresh` 在 0x296D 后补推，`OnGerPosList` 按真实装备枚举。`vertical_slice` **409 ×2**、
`persistence_check` **259**（M41 净 +4；phase 71 五条）、`stub_report` **255/1001**。arm64 原 UI：
升装 10316@pos4 `0x2973 in=25B→out=18B`；阵型宝石面板「卸下」`0x2971 in=9B→out=10B`；
修复 `0x2972` 第二字段必须回 gerID（非 itemUID）的协议 bug 后 UI 槽位/有效星级即时清空。规格
`M41_ITEM_EQUIP.md`。下一步：继续按 `stub_report` 选低成本只读/写切片；B8 剩余 1001 条桩只登记不批量实施。

**上一轮（2026-12-21）**：**M40 StoneWar（符文争夺战）基础信息帧已完成协议级 + 持久化断言 + arm64 原 UI 加载阶段验收（无 schema 变更，仍 v51）**：
`cs_stone_info 0x2A95→0x2A96` 改为真实只读默认帧 handler（10 callers，19 字节全 0：
`u8/u32/u16/u16/u32/u16 + u16 count + u16`）；无 schema/`frame.hpp`/`protocol.yaml`/`--self-test` 改动。
`vertical_slice` **408 ×2**、`persistence_check` **255**（phase 70 一条跨 SIGKILL）、
stub_report **253/1003**。arm64 原 UI 冷启动加载阶段实收 `0x2A95 in=0B -> 0x2A96 out=19B`
并正常进入主城；试炼页列表滚动到符文争夺时客户端 `PM_NodeEntranceIndexUnit::checkWarning`
发生独立 SIGSEGV（未点击行）。规格 `M40_STONEWAR_INFO.md`。下一步：按 stub_report
选下一片剩余高调用者（如 `cs_item_up_equip` / `cs_item_down_equip`）；StoneWar 其余写帧
与 B8 剩余 1003 条桩只登记、不批量实施。

**早前（2026-12-21）**：**M39 公会申请/搜索/日志/邀请已完成协议级 + 持久化断言 + arm64 原 UI 日志面板验收（无 schema 变更，仍 v51）**：
六个 STUB 相邻 +1：`0x33FF→0x3400`（取消申请）、`0x3401→0x3402`（同意入会）、
`0x3403→0x3404`（拒绝入会）、`0x3412→0x3413`（空日志）、
`0x341B→0x341C`（原始名字搜索 + summary 行）、`0x3451→0x3452`（邀请）；
`agree_join` 复用 `JoinGuild` 写 `guild_member`，无 schema/`frame.hpp`/`protocol.yaml`/`--self-test` 改动。
`vertical_slice` **407 ×2**、`persistence_check` **254**（phase 69 两条跨 SIGKILL）、
stub_report **252/1004**。arm64 原 UI 点击公会 `动态` 打开 `PM_LayerUnionLog`，
实收 `0x3412 in=0B -> 0x3413 out=0B`（截图 `artifacts/m39_guild_log_20261221.png`）。
规格 `M39_GUILD_APPLY_SEARCH_LOG.md`。下一步：按 stub_report 选下一片剩余高调用者；
公会其余写/读命令与 B8 剩余 1004 条桩只登记、不批量实施。

**早前（2026-12-21）**：**M38 公会管理写命令已完成协议级 + 持久化断言 + arm64 原 UI 公告/口号写帧验收（无 schema 变更，仍 v51）**：
五个写 STUB 相邻 +1：`0x3407→0x3408`（踢人）、`0x340D→0x340E`（公告）、
`0x341D→0x341E`（职位/转让）、`0x3434→0x3435`（弹劾会长）、`0x3438→0x3439`（口号）；
全部复用 `guild`/`guild_member`，无需改 `frame.hpp`/`protocol.yaml`/`--self-test`。
`vertical_slice` **403 ×2**、`persistence_check` **252**（phase 68 两条跨 SIGKILL）、
stub_report **246/1010**。arm64 原 UI 已点击公告/口号编辑并实收 `0x340D→0x340E status=0`、
`0x3438→0x3439 status=0`（截图 `artifacts/m38_guild_notice_20261221.png`）。
规格 `M38_GUILD_MANAGEMENT.md`。下一步：按 stub_report 选下一片剩余高调用者；
公会其余写/读命令与 B8 剩余 1010 条桩只登记、不批量实施。

**上一轮（2026-12-21）**：**M37 公会成员权限与弹劾列表基础帧已完成协议级 + 持久化断言 + arm64 原 UI 验收（无 schema 变更，仍 v51）**：
三个只读命令相邻 +1：`0x3426→0x3427`（会长 `[1..7]` / 副会 `[2,4]` / 普通成员与无公会空）、
`0x344C→0x344D`（无公会 allowed=0；有公会 allowed=1 + 非会长 roleID 列表）、
`0x340F→0x3410`（固定 status=0 + count=0）。无需改 `frame.hpp`/`protocol.yaml`/`--self-test`。
`vertical_slice` **399 ×2**、`persistence_check` **250**（phase 67 跨 SIGKILL）、stub_report **241/1015**。
arm64 原 UI 已从公会成员按钮 `0x25a` 打开 `TK_LayerMemberManager` 两行成员（截图 `artifacts/m37_guild_members_20261221.png`）。
规格 `M37_GUILD_MEMBER_POWER.md`。下一步：按 stub_report 选下一片剩余高调用者；公会写命令与 B8 剩余 1015 条桩只登记。

**上一轮（2026-12-21）**：**M36 王者争霸基础帧已完成协议级 + 持久化断言（无 schema 变更，仍 v51）**：
三个 STUB 改真实 handler：`0x3481→0x3482` 空赛季 11 字节、`0x3485→0x3486` open 回显、
`0x3496→0x3497` 空体（触发回放重载）；全部相邻 +1，无需改 `frame.hpp`/`protocol.yaml`/`--self-test`。
`vertical_slice` **396 ×2**（同库重启双账号全绿）、`persistence_check` **249**（phase 66 跨 SIGKILL）、
stub_report **238/1018**。原 UI 入口 `createEntryDialog` 返回 0、赛场菜单无 KingRace 项，**不可达，未跑 arm64**。
规格 `M36_KINGRACE_BASIC.md`；B8 剩余 1018 条桩只登记。

**上一轮（2026-12-20）**：**114 成就（`xml/task` type 3，205 行）已完成协议级 + 持久化断言（无新增协议、无 schema 变更，仍 v51）**：
复用 `cs_task_get_info 0x4E87` / `cs_task_operate 0x4E89` 与 `task` 表；实现 `EvaluateTask` 的
`2001` 战力、`2002` 竞技场名次、`2005` 同时出战、`2202/2203` 世界首领晚/午排名与既有
`104/300/2012`，未建模的 `409/2201/2207/2208/2224/2225` 保持 `(2,0)`；新增
`PushAchievementChange` 经 `0x4E8C` type 3 推送并按连接去重，多个状态变更 handler 先
`SaveRole` 后推送；`vertical_slice` **393 ×2**（+3）/ `persistence_check` **245**（phase 31
+1、phase 64 三条）。未跑 arm64 原 UI（`M34_ACHIEVEMENT.md`，成就页签/成就完成弹窗待 B7）；
B8 剩余 187 条协议桩覆盖只登记、不在本轮实施。

**上一轮（2026-12-20）**：**804/716/713 家园收尾 7 条（`PM_HomeLandManager`，schema v51）已完成协议级 + 持久化断言**：
`0x5145/0x514B/0x514D/0x5150/0x5152/0x5154/0x5156/0x5159` 全部真实 handler，
`xml/home/home_state` 升阶、`home_task` 7+5 懒种子与开始/提交/停止、`home_cirrus` 8 行
战斗/生产/领奖、兑换 20045 与 `0x279F` 推送；新增 v51 三表/列；`vertical_slice`
**390 ×2**（+9）/ `persistence_check` **241**（phase 63 三条 + v50→v51 迁移）。
未跑 arm64 原 UI（`M33_HOME_TASK_CIRRUS.md`）；下一步按 P0：**114 成就**；B8 剩余
187 条协议桩覆盖仅登记为后续，不在本轮实施。

**上一轮（2026-12-20）**：**110 联系GM（`PM_FeedBackInterface`，schema v50）已完成协议级 + 持久化断言**：
`cs_role_suggest_open 0x2794→0x2795`（`u8 open=1`）、`cs_role_suggest
0x2796→0x2797`（两段长度前缀字符串 title/content → `u8 status`，0 受理 / 1 拒绝）；
无角色/空串/截断/600 秒冷却拒绝，受理写 `feedback` 表并回 0；schema v49→v50 新表
+ 索引；`vertical_slice` **381 ×2**（+3）/ `persistence_check` **238**（phase 62 三条）。
未跑 arm64 原 UI（`M32_FEEDBACK.md`）；下一步按 P0：**804/716/713 home 剩余 7** →
**114 成就**。

**上一轮（2026-12-20）**：**404 膜拜钻石兽（`TK_LayerUnionOrz` / `TK_UnionManager`，schema v49）已完成协议级 + 持久化断言**：
`cs_family_worship 0x343A→0x343B`、`cs_family_worship_fight 0x343C→0x343D`、
`cs_family_worship_info 0x343E→0x343F`、`cs_family_worship_limit 0x3443→0x3444` 全部落地，
推送 `0x3440/0x3441/0x3442` + `0x4E8C`；`type 1` 膜拜/`type 2` 刷新、个人 3/公会 10/奖池 5、
1000 金币刷新；`xml/task` type 6 条件 800/801/802/803 与 17 个任务（含 64001 挑战
7020 钻石兽、战斗奖励暂存、领取扣池）；`role`/`guild` 7 列 schema v49；`vertical_slice`
**378 ×2**（新增 10 条）/ `persistence_check` **235**（phase 61 三条）。未跑 arm64 原 UI
（`M31_WORSHIP.md`）；下一步按 P0：**110 联系GM → 804/716/713 home 剩余 7 → 114 成就**。

**上一轮（2026-12-20）**：**103 合成炉（项目 P0）已完成协议级 + 持久化断言（schema 仍 v48）**：
`PM_ComposeInterface`/`PM_ComposeMgr` 九条命令（`0x3391/0x3397/0x3399/0x339C/0x339E/
0x33A0/0x28EF/0x28F1/0x28F3`）全部落地：kind 1..9 合成/随机/升星石/训练师 Z/阵型/
超精灵/涅槃、20 行 mega 表、镜像 500/1000/2000 钻石与进程内 pending、`SaveGers` 写入
`type_id`；`Catalog` 加载 combine/RandomCombine/megaGer/mirror/alphager_compose/
zequip_trainer_compose/supergeneral 与 commonconfig 合成键；`vertical_slice` **368 ×2**
（新增 18 条）/ `persistence_check` **232**（phase 60）。未跑 arm64 原 UI
（`M30_COMBINE.md`）；下一步按 P0：**404 膜拜钻石兽 → 110 联系GM → 804/716/713 home
剩余 7 → 114 成就**。

**上一轮（2026-12-20）**：**115 分解炉（项目 P0）已完成协议级 + 持久化断言（schema 仍 v48）**：
`ItemManager` 五条 STUB 全部改为真实 handler：`0x2994/0x2995` 分解（kind 1..5、
最多 10 件炉内材料）、`0x2999/0x299A` 耗 1 还原药剂替换、`0x2997/0x2998` 扣 30
钻石替换、`0x299B/0x299C` 与 `0x299D/0x299E` 两条成本查询；`Catalog` 解析
`equip_decompose`/`equip_dec_grade`/`decompose_book`；pending 仅进程内存，schema
仍 v48；`vertical_slice` **350 ×2** / `persistence_check` **229**（phase 59）。
未跑 arm64 原 UI（`M29_DECOMPOSE.md`）；下一步按 P0：**103 合成炉 → 404 膜拜钻石兽
→ 110 联系GM → 804/716/713 home 剩余 7 → 114 成就**。

**上一轮（2026-12-20）**：**109 商店补齐已完成协议级 + 持久化断言（schema v48）**：
`TK_ShopManager` 剩余 8 条 STUB（0x29D6/0x29E0/0x29E2/0x29E4/0x29E7/0x29EC/0x2657）
+ `PM_ChargeInterface 0x2EBC` 全部改为真实 handler；`ResponseCommandFor` 增加
`0x2EBC→0x2793`；`Catalog::ShopGoodsOfShop` 合成商店 6666/50000（37/725 商品）；
`Role` 五钱包 + `shop_refresh`/`shop_limit_use` 表 v47→v48；`vertical_slice`
**343 ×2** / `persistence_check` **225**（phase 58）。未跑 arm64 原 UI
（`M28_SHOP_FULL.md`）；下一步按 P0：**115 分解炉 → 103 合成炉 → 404 膜拜钻石兽 →
110 联系GM → 804/716/713 home 剩余 7 → 114 成就**。

**上一轮（2026-12-20）**：**旧签到 113（`PM_DailyRewardDataManager`，schema v47）
已完成协议级 + 持久化断言**：`0x50DD/0x50DE` 月签+累计两列表、`0x50E0/0x50E1`
type1 顺序签 / type2 累计档位 5/10/15/20/25(/30)；新表 `legacy_sign`/`legacy_sign_sum`
v46→v47；`--self-test` 2 条；`vertical_slice` **332 ×2** / `persistence_check`
**223**（phase 57）。本轮未跑 arm64 原 UI（`M15_LEGACY_SIGN.md`），下一步先做
**Track 3 — 109 商店补齐**。

**上一轮（2026-12-20）**：**M27 切片 8 传奇扭蛋 / 点券商城已完成协议级 + 持久化断言
（schema v46）**：`0x2F00/0x2F01` 价格 280/2800、`0x2EFE/0x2EFF` 单抽/十连扣点券
1/2 分发 `xml/item/showGer` 33 只精灵、pre-push `0x27B3` 余额与 `0x28EA` 新精灵；
新列 `role.ticket` v45→v46；`--self-test` 2 条；`vertical_slice` **331 ×2** /
`persistence_check` **220**（phase 56）。本轮未跑 arm64 原 UI（`M27_GACHA.md` §8）。

**当前优先级：先推 ARM64 清单**。所有必须 arm64 确认的项目、口径、完成标准与
会话估算统一维护在 `ARM64_CHECKLIST.md`：A 区 **16 项全部完成（2026-12-17/18）**，
B1–B6、B4 尾（`0x3a06/0x3a31/0x3a33`）、B4 尾 2（`0x5b05/0x5b07/0x5b0b/0x5b0d`）、
B4 尾 3（技能冷却持久化 + `0x39ed/0x39ef/0x39f6/0x39f7/0x39f9/0x39fd/0x3a04` +
Type-105 拆行）与 C1 已完成，B 区仅余 B7（以后每个新玩法按需走协议断言 + 真机验收）；
B 档清单已收口，无待办切片。开工先看清单，纯服务端数值调整不占真机。
**B4 尾 3 已完成并完成 arm64 原 UI 验收**（2026-12-20，schema v43：`plane_skill_cd` 表 +
七命令 + Type-105 按份拆行/`0x2984` 全量刷新，详见 §1）；后续新功能继续按 B7 规则
（协议断言 + 一次 arm64 原 UI 验收）推进；剩余仅 `airport_nature` 表数值全 0 未参与
计算（不阻塞）。

**2026-12-19 C1 批 6 收尾全量回归已完成**：B 区收口审计通过（B7 仅规则项、B4 相邻命令
不阻塞、`stub_report` 155 个冷启动桩最高 4 次且均为被动信息帧）；服务重启+冷启动
`M5 PASS (error get=0)` 后录屏并逐屏点通所有可达主线/日常面板，真实战斗 30058 3★
写库并在重启后保持（`level=3 exp=27 energy=179`、`used=1`），`adb logcat` 0 SIGSEGV；
转生后 level1 下 `赛场`/`宝典` 原生等级门槛正常提示；新增 `tools/deploy.sh` 已实测；
`tools/coords.json` 补齐 `egg_panel`/`chapter_island`/`dungeon_list`/`dungeon_detail`/
`battle_result`/`world_boss_panel`/`brood_panel`/`bag_panel`/`task_panel`/`dsign_panel`/
`mail_panel` 等实测坐标；回归后恢复 `/tmp/pkq_c1_before.db` 并清 WAL，终态与 B6 一致。

**2026-12-19 B6 概率公示面板已完成**：`ResponseCommandFor` 补 `0x5B69→0x5B6B` 与
`0x5B6C→0x5B6F`；`world.hpp`/`world.cpp` 新增 `OnRateInfo/OnRateClass/OnRateSearch`
与只读 `BuildRateClasses`（4 类：扭蛋概率/装备礼盒/精灵蛋/其他礼盒）；全部概率以
0.01% 为单位，按自建模型精确填入（扭蛋星级权重、礼盒同星池均匀分摊、精灵蛋 N 种等概率、
金币箱 `金币*1000`），搜索回显 `ids+keyword` 后按关键词/id 过滤。测试 `vertical_slice`
**308 ×2**（两个 fresh DB）、`persistence_check` **207**、`--self-test` 映射断言；
真机原 `PM_LayerRateMain` 面板/分组/搜索截图 `artifacts/b6_*_20261219.png`，
坐标写入 `tools/coords.json`（`rate_panel`、`flow_b6_rate`）。

**2026-12-19 B5 转生真实规则已完成**：`RoleLevelCapForRank`（基础 300，每次转生
+300，600 表顶）与 `Role::LevelCap`/`Role::AddExp` 封顶；`OnRoleDoTransmigration`
成功设 `role_rank += 1 / level = 1 / exp = 0`、先 `SaveRole` 再回 `u32 1`，并在
`0x27B6` 前 pre-push `0x277C exp=0`、`0x277B level=1`；`cs_version 0x300E` 动态写
当前角色上限（登录前 300、rank1 600）；`kRoleRankNeedLevel` 改 300；
`Role::AddGerExp` 仍用 `kMaxLevel=50` 不影响精灵。测试：`vertical_slice` 304 ×2
（`cs_version` 300/600、needLevel=300、拒绝后 level/exp/rank），`persistence_check`
207（phase 34 转生归 1/清零/pre-push/600/SIGKILL，phase 52 真实扫荡 300 封顶、
599→600、600 表顶与 SIGKILL）；真机 `artifacts/b5_*_20261219.png`；规格
`M19_TRANSMIGRATION.md` §2.2/§2.2.1/§3/§5。

**2026-12-19 B4 飞机技能/升级已完成**：`xml/item/megaaircraft` 55 个模板与
`xml/airplane_skill/airplane_skill` 60 个技能进 catalog（`airplane_skills()` /
`FindAirplaneSkill()` / `mega_aircraft()` / `FindMegaAircraft()`）；`0x39d3` 按当前模板的
`<updateneed>` 扣 `20007` 金币 / `20008` 钻石 / 其它背包道具并推进 `karos.plane_level`；
`0x3a08` 用 Type 105 道具 `23101..23415` 推导最多 4 槽技能行并写会话冷却（成功
`u8 pos + u32 useTime`，拒绝 1B）；`0x39e5` 9B/行、`0x39e0/0x39e5` 的 `fly/speed` 读模板；
schema v39→v40 `karos.plane_level` + phase 51；`vertical_slice` **303 ×2**、
`persistence_check` **202**。真机原面板升级 + 技能冷却截图
`artifacts/b4_plane_*_20261219.png` / `b4_skill_used_20261219.png`；规格 `M24` §13。

**2026-12-19 B3 其余高命中桩已完成**：六组命令全部真 handler 落地，schema **v39** 新表
`role_flag(role_id,kind,flag_key,flag_value)`（kind 1 `PM_CommonDataManager`、kind 2
`TK_TutorialManager`），v38→v39 迁移 + phase 50；`0x2D51` 的 kind1 shape 夹 1..3（防
`getGerAnimationByGerIDByShape` 空 spine 触发 `spSkeleton_create` SIGSEGV）、kind5 用
`xml/role_head_frame` 1..117；`0x38A8 → 0x38AD`（不是 +1）；真机六条实收帧、头像框/培育室
原面板截图、KingRace/Horn/PkqBook 入口不可达证据并入 `ARM64_CHECKLIST.md` B3 /
`NEXT_STEP.md`；基线 **vs 300 ×2 / pc 200**，`tools/coords.json` 已补实测坐标，
截图 `artifacts/b3_*_20261219.png`。

**2026-12-19 B2 活动中心 / 日常系统已完成**：活动列表/详情/帝王签到/偶像王/公园时间/
问卷 + tvcard 两帧 + 招财 `0x2790/0x279A→0x279C` + 活动中心领体力 `0x278E/0x2EA7`
全部落地；`role.coin_buy_times` schema v38 + 快照字段 31，`role_daily` key 14/15/16 接
任务条件 `2012`/`130`；真机从主城 `活动 (418,466)` 点通招财两次、第三次客户端弹 VIP
上限提示，体力泉水鱼盘 `(130,1520)` 发 `0x278E` 变鱼骨，冷启动后金币/体力/次数/鱼骨
均保持；`0x2E7E` 十行必须 `isSpecial=1`（否则内置 10 个函数入口会被 config 节点重复
并抢占初始选中，招财页变空白通用详情页）；基线 **vs 299 ×2 / pc 197**，
截图 `artifacts/b2_*_20261219.png`，规格并入 `ARM64_CHECKLIST.md` B2 / `M16_TASK.md` §4。

**2026-12-18 B1 扭蛋剩余三条已完成**：`cs_box_item 0x2EE1` / `cs_box_item_multi 0x2EED`
/ `cs_box_shopboxdtl 0x2EF4` 加进 `HandleCommand`；开箱回包 = `u8 status, u16 n,
n×{u8 wire_type, u32 value}, u16 itemId`（status 1 成功 / 2 拒绝），多开合并同类行并
pre-push 道具/新精灵/货币，礼盒库存由客户端用尾 itemId 自删（不推 0x297b/0x2976）；
`0x2EF5` = 9 × u32 下一个本地零点。真机背包礼盒页开 84×1 + 81×2、`frida_shopdtl_state.py`
读 3×3 刷新时间、扭蛋面板回归全部通过；规格 `M27_GACHA.md` §2.6/§2.7/§4.4/§6，基线
**vs 293 ×2 / pc 194**。

**2026-12-18 A16 转生入口/UI 已完成**：主城 `队伍(94,2119)` → 训练师头像 `(81,272)`
→ `PM_LayerFormationTrainerEquip` → `转生(287,1167)` → `0x27b7→0x27b8` →
`PM_LayerMainTrainerRank`（`(50/50)/(0/0)/(27/1)` 全勾）→ `转生(540,1737)` →
`0x27b5→0x27b6` status=1 → `0x27d9` + DB rank 0→1 → 道馆第 11「烟墨道馆」变
「挑战」/第 12 绿岭仍锁 → 重启服务+冷启动后仍挑战（`M19_TRANSMIGRATION.md` §3.3）。

**2026-12-18 A15 龙穴面板入口/渲染已完成**：真实入口 `时空要塞(0x2c4) → 巨龙遗迹 →
进入战场(540,1958)` 发 0x3a23 → pre-push 0x3a12（6 槽，193B）+ 0x3a24（68B）→
`PM_LayerDragonMain` 打开，无 SIGSEGV，5 小首领+大 boss 倒计时/宝箱/伤害排名/buff
文案可见；根因与协议/DB/截图证据见 `M23_DRAGON.md` §7、`M24_GUILD_PLANE.md` §4。
线缆修复：`world.hpp` 改 `kDragonNormalIslandSlots=5` / `kDragonActiveIslandRows=6`，
`DragonTargIdForNature`/`DragonNatureForTargId` 只收发 1..6，`0x3a12` 与 `0x3a23`
pre-push 各 6 行，`0x3a0d` 只收 1..5；vs/pc 同步，基线 **vs 287 ×2 / pc 192**。

**2026-12-18 A10–A14 真机验收已完成**：主城平移后进 `PM_LayerHomeLandMain`，完成
A11 解锁 plot2、A10 播种/到期 `0x4ef9` 归一化/收获奖励模板、A12 右箭头 `0x5149`/
`0x5152` 进朋友家园并打开 `PM_LayerMachineInformation`、A13 背包 7210→7010 与
4501→5010 合成、A14 守护设置与交配冷却广播（`0x4efc`/`0x4efa`/`0x4f06`/`0x4f07`）。
剩余边角：朋友加能量按钮在 `PM_LayerMachineInformation::updateButton` 被隐藏，面板上
未点出（协议级覆盖）；A14 重启后冷却保持由 persistence 阶段 41b 覆盖。下一步 A15。

**2026-12-18 A10–A14 家园收尾（schema v37）**：`homeland` 新增五个字段并完成
v36→v37 迁移；收获尾奖励弹窗、顺序解锁/错误码、朋友家园（离线 role 加载 + 朋友
加能量 + 日志 actor 名）、64 条合成配方与 0x4f09 三态、守护/交配/冷却/广播全部
落地。`vertical_slice` **274 → 286 ×2**（A10 奖励块、A11 两种拒绝、A12 朋友链、
A13 四分支 + 64 行表、A14 守护/交配/冷却），`persistence_check` **185 → 192**
（phase 37 六块解锁 + v36→v37 迁移、phase 41a 成熟归一化/0x4ef9 timed push、
phase 41b 守护/合成/交配跨 SIGKILL）。build / `--self-test` / ctest 1/1 全绿；
规格见 `M22_HOMELAND_FARM.md` §7。

**2026-12-18 A8 图鉴 + A9 宝典真机闭环收尾**：A8 补 HUD reset / prime manager / tab
槽守卫三处客户端补丁并恢复 pushLayer 参数，主城 `(95,1182)` 原入口打开图鉴并完成
tab 切换/宝箱 0x2D5B 领取/0x2D57 推送/重启持久化；A9 新增 schema v36 `handbook_read`、
0x5AAD→0x5AAE 详情红点、入包推送 0x5AAC + 0x5AA3 + 0x5AB5，真机红点/推送/重启均验；
基线 **vs 274 ×2 / pc 185**，截图 `artifacts/a8_*`、`a9_*_20261218.png`，日志见
`NEXT_STEP.md` 2026-12-18 A8/A9 条目。下一步：按清单推进 A10–A14 家园五个尾巴。

**2026-12-18 A7 主城「冒险」原入口真机闭环收尾**：`patch_client_loading.py` 不再把
`PM_AbsolvedInterface::allowShow` 打成 0，重新生成 `libgame_fix28.so`；主城底栏
`PM_AbsolvedEntranceWnd (540,2119)` 真实可点，直接进入原 `PM_LayerAbsolvedIland`
→ 第7章 `cs_battle_info` → 原 `PM_LayerDungeonUnit` → 原 `PM_LayerDoungenDetail`，
可返回主城，全程无 frida 注入面板/无 DB 改动；基线保持 **vs 272 ×2 / pc 184**。
截图 `artifacts/a7_*_20261218.png`，日志见 `NEXT_STEP.md`。

**2026-12-18 A5 下一章解锁/切页真机闭环收尾**：`sc_battle_progress` 改每页一行
frontier + 尾部 `u8` 页提示，奖励列表独立聚合；真机从原副本界面打通 30001/30002，
章节岛即时解锁第2章、困难页签独立、第2章双副本层可进，重启冷启动保持；恢复验收前
db 后显示第5/6章 24/24、第7章 0/30。基线 **vs 272 ×2 / pc 184**，截图
`artifacts/a5_*_20261218.png`，日志见 `NEXT_STEP.md` 2026-12-18 条目。下一步：
① 按清单推进 A7 主城「冒险」原入口（303 节点 + fix28 allowShow 隐藏）；② 之后 A8
图鉴面板原入口与 0x2D5B/0x2D57 刷新、A9 宝典红点/推送；③ A7 起真机必须走主城原入口，
不能用 `frida_open_chapter.py` 直开冒充完成。

**2026-12-17 A4 章节 Boss 宝箱真机闭环收尾**：`cs_battle_obtain_boss_reward
0x27F1 → 0x27F2` 原面板验收通过（`M8_DUNGEONS.md`）；把 `sc_battle_progress` 最后
一字节改为状态 4/5/6，0x27F2 补 `u16 rewardRows + p_reward_info2` 行，奖励/货币改
pre-push；基线 **vs 271 ×2 / pc 183**，截图 `artifacts/boss_box_*_20261217.png`。
下一步：① 按清单推进 A5 下一章解锁 → A6 真战斗动作流 → A7 主城 303 入口；
② A5 真机继续用 `frida_open_chapter.py` 直开章节岛（注入层 z=100，需降到 1 才能
看到客户端 z=2 的 `PM_LayerBossBoxDetail`/后续弹窗）；③ 之后补 M27 剩余三条
`cs_box_item 0x2EE1` / `cs_box_item_multi 0x2EED` / `cs_box_shopboxdtl 0x2EF4`；④ 按
`stub_report.py` 命中表继续挑桩（`0x2D51` 5 次 / `0x608E` 5 次 / `0x348B` 4 次等）。

**2026-12-17 A3 星级宝箱真机闭环收尾**：`cs_battle_star_reward 0x27E9 → 0x27EA`
原面板验收通过（`M8_DUNGEONS.md`）；修复 0x27EA 领后位图/行数帧布局、
`cs_battle_info` 的 `starRewarded` 硬编码 0、道具/货币 pre-push；基线 **vs 271 ×2 /
pc 183**。下一步：① 按清单推进 A4 Boss 宝箱 → A5 下一章解锁 → A6 真战斗动作流；
② A7 主城 303 入口仍欠，A4/A5 真机继续用 `frida_open_chapter.py` 直开原章节岛；
③ 之后补 M27 剩余三条 `cs_box_item 0x2EE1` / `cs_box_item_multi 0x2EED` /
`cs_box_shopboxdtl 0x2EF4`；④ 按 `stub_report.py` 命中表继续挑桩（`0x2D51` 5 次 /
`0x608E` 5 次 / `0x348B` 4 次等）。

**2026-12-17 A2 副本扫荡真机闭环收尾**：`cs_battle_dungeon_raids 0x27E6 → 0x27E7`
原面板验收通过（`M8_DUNGEONS.md`）；修复 `p_reward` 第三张 `p_ger_view` 列表、回包
`u8` 次数扣减语义与金币/体力 pre-push；当时基线 **vs 270 ×2 / pc 183**。

**2026-12-17 A1 扭蛋真机闭环收尾（M27）**：五条命令
`0x2EE3/0x2EE7/0x2EEB/0x2EEF/0x2EF1` 落地并完成原面板真机验收，规格 `M27_GACHA.md`
§6；免费计数在 `role_daily` 8..13，奖池按层/星级自建权重（客户端无原概率表）。
收尾时基线 **vs 269 ×2 / pc 183**（A3 后现为 271 ×2）。

**2026-12-17 续（不依赖 ARM64 的推进）**：`sc_ger_detail` 0x28B1 已改成真实属性帧
（`GerProto::attributes` 解析 `xml/general` 的 `<Atrributes>`；vs 第 5 步校验 70/70
字节、第 12 步改从 `cs_ger_info` 读经验）。新增 `tools/stub_report.py`，用服务端
`[net] ... cmd=0xXXXX` 日志统计客户端实际命中的零值桩（现为 123 条真实现 / 1131 条桩）。
本地 arm64 AVD 的 `system.img` 已补齐（腾讯镜像，no houdini）并跑通 `m5_launch.sh`：
`M5 PASS (error get=0)`，客户端在主城、frida-server 在线；本次日志实测 256 请求 /
215 个不同 cmd / **命中桩 174 条**。下一步按命中表逐条补 handler。

**2026-12-17 原生 arm64 验收 Q1/Q2（本机 AVD，no houdini）**：
- Q1 扭蛋结果弹窗：用 `SocketClient::testResponse` 注入真实 0x2EE4 布局（`status=1,
  count=1, type=7, value=(5020<<16)|1`，另见 `TK_ShopManager::sc_box_shop` 的
  type 1..6 固定道具映射）→ 原 `PM_LayerNewEgg`/`PM_LayerCardBoxShow` 抽卡动画 →
  「恭喜主人获得」卡面渲染成功，无 SIGSEGV；工具 `tools/frida_box_shop_result.py`，
  截图 `artifacts/box_result_popup_20261217.png`。服务端 `cs_box_shop`（0x2EE3）仍是
  零值桩，下一步按命中表补。
- Q2 副本/冒险真战斗：`cs_battle_info`（0x27DB）第二字段实为 **chapterId**（不是
  dungeonId，`PM_ChapterInterface::onEntryClicked @0x120fe48` 传接口 `+0x2c`）；
  `World::OnBattleInfo` 已改成按章节查表（vs 与 persistence helper 改传章节 id）。
  因 `冒险` 仍是空节点/被 fix28 隐藏，`tools/frida_open_chapter.py` 直开原
  `PM_LayerAbsolvedIland`：章节岛地图 → 点岛 → `PM_LayerDungeonUnit`（两条副本）→
  阿柏蛇详情 → 决斗 → 真实战斗场景 → 胜利结算（3星，训练师经验12/金币12）→ 确定回
  地图（体力 120→119、次数 30/30→29/30），全程无崩溃；截图
  `artifacts/chapter_battle_victory_20261217.png`。`cs_battle_challenge` 仍是 mode 0
  空动作流，结算伤害排名 0(0%) 是已知缺口。基线：vs **256 ×2**、pc **182**。

**当前指针（2026-11-15 批 5 切片 5 收尾后）**：批 0–4 全关，**批 5 的四个切片
（真实竞技场 / 世界聊天含原面板 / 好友送体力 / 飞机赛季排行榜）全部落地**，vs
**256 ×2** / pc **182**；下一步是批 6 收尾（回归、录屏、部署脚本）。批 4 的注入管线 +
**三个模块**都已落地——模块 1 家园主城（`cs_home_info` 0x5141 / `cs_home_build` 0x5143，
schema v29，规格 `M21_HOMELAND.md`，真机主城 `商店 LV.0 → LV.1`）；模块 2 家园种植
（`cs_homestead_get_info` 0x4eed → 0x4eee、`cs_homestead_seeding` 0x4ef7 → 0x4ef8、
`cs_homestead_harvest` 0x4ef5 → 0x4ef6、`cs_homestead_uproot_seed` 0x4ef3 → 0x4ef4，
schema v30 `homeland_machine`，规格 `M22_HOMELAND_FARM.md`）；模块 3 龙穴
（查询 0x3a0f/0x3a11 + 写操作 0x3a0d/0x3a18/0x3a1c/0x3a1f/0x3a21 + 切片 3 的
激活 0x3a1a、角色详情 0x3a25、岛屿详情 0x3a29、广播 0x3a2f，
schema **v31** `dragon` + **v32** `dragon_island`，规格 `M23_DRAGON.md`，
vs **218 ×2** / pc **166**；真机上五条写命令都真的改了库：
`dragon_island 120 = 92705`、`dragon_island 6 = 98541`、`box_opened = 0x03`、
`bought = 3`、`attack = 6`、`damage = 8754`）。
模块 3 之后的**批 4 模块 4（公会 / 飞机，M24）已四刀落地**（规格 `M24_GUILD_PLANE.md`）：
公会七条 `cs_family_*`（schema v33）、飞机报名/打矿/买次数/取消（schema v34）、
战场 `PM_LayerKarosMain` 真机渲染、以及本轮「战场能动了」——`cs_carlos_mov` 0x39e6
飞行 + `cs_carlos_mine_detail` 0x39e2 落地占矿 + `sc_carlos_update` 0x39ec 推送
（真机见采集环与归属角标）。这一刀顺带修掉两个**会崩客户端**的坑：`fly` 字节其实是
`xml/item/megaaircraft.xml` 的飞机模板 id（发 0 会崩在
`PM_NodeKarosAirCraft::setTemplete`），以及 0x39e0 的 players 表必须包含自己那架
（`PM_LayerKarosMain::init` 先按表建节点、再按 key 标「我方」）。
vs **240 ×2** / pc **174**。切片 5（2026-11-14）把两张欠账一起补了：真机**已复现**「我方
飞机精灵出现在图上并飞过去」，而且发现并修好了真 bug——飞机停在矿上之后客户端**一条命令都
不发**（`0x39ea` 是面板点击，不是定时器），所以顶上那条 `资源：x/3000` 永远是 0。现在服务端
按墙钟每秒推一次 `0x39ec`（**整张盘**：我 + 五座矿，因为 `sc_carlos_update` 开头就把
manager 的 players/mines 两个数组全清掉），并且飞机到点**不需要客户端吭声**也能落地采集。
vs **242 ×2** / pc **175**；细节与真机读数见 `M24_GUILD_PLANE.md` §11。

**批 5 切片 1（2026-11-15）：竞技场变成真人对战**（规格 `M13_ARENA.md` §4.2）。`0x2A31`
不再只是自造阶梯：**库里每一条别的 role 行都成了对手**（在线离线都算，名字/等级/名次
原样下发，战力 = 它自己那队精灵的 `attack*2+hp`），NPC 只在凑不满 5 行时补位，且会跳开
真人已占的名次。`0x2A34` 打真人时对手是**它自己的首发精灵、它自己的等级**（不是镜像），
向上赢则**两边名次互换**（赢家占被打者的名次、被打者掉到赢家原来的名次，被打者离线就只
改 `pvp_rank`/`pvp_best_rank` 两列，在线还额外推一帧 `0x2A32` 让开着的面板自己刷新）。
两个号都在默认 2000 时**并列不换位**（换位需要两个不同的数字，这是有意的取舍）。
vs **245 ×2**（新增步骤 20z：真行的敌兵字段 = 第二个号的首发精灵、两边帧头同时换位）/
pc **178**（新增阶段 33：1900↔2000 互换 + SIGKILL 后两边都保持）。

**批 5 之前的清债（2026-11-15）：公会创建在原面板里跑通，公会 L2 收口**（`M24` §12）。
主城 `公会` → `创建公会` → 输入 `pkqunion` → `创建`：日志 `family create role=1 guild=1
name=pkqunion pay=diamond`、库 `guild`/`guild_member` 各一行、钻石 `18382 → 18082`（−300），
客户端自己切进 `公会大厅`（`成员：1/20`，截图 `artifacts/guild_create_20261115.png`）；
冷启动 + 服务端重启后 `0x3405` 直接回 `noUnion=0`，点公会就是大厅。
**服务端零改动**，两个卡点都在真机侧：① SDK 的红包原生浮层压在弹窗中央，点它会拉起
用户中心 webview，关回来后 socket 重连但不再 `cs_account_login`（之后点击全哑）——
工具 `tools/frida_hide_sdk_popup.py`；② `PKQTEST` 的 `test` 命中客户端
`xml/dirtyword_new.xb`（292,393 行）→ `20000094`，换 `pkqunion` 一次过。
vs **246 ×2**（新增 28r+：`payWithDiamond=1` 必须真扣 300 钻）/ pc **178** 不变。

**批 5 切片 3（2026-11-15）：好友送体力**（`TK_FriendManager`，schema v35）。
先纠口径：上一轮说的「friend 51 条」是 `protocol.yaml` 里带 friend 的 55 条**全部**
（含友谊营地/友谊赛两套独立系统），真正的好友面板是 **9 请求 + 15 应答**，送体力闭环只用
**3 请求 + 1 推送**。`cs_friend_get_list 0x2db5`（`u8 type` → `0x2db6` `u8 type, u16 n,
n×22 字段, u8 已领, u8 上限`）、`cs_friend_send_energy 0x2ddd`（`u32 roleID` → status **1**
才是成功且后面才跟 `u32 roleID`）、`cs_friend_give_energy 0x2de0`（`u16 n + n×u32` →
status **0** 才是成功）、一键 `0x2de3`（回 **`0x2de1`**，`ResponseCommandFor` 要单独映射）
与 `0x2de5`（回 `0x2de6`）、推送 `0x2ddf`。
「好友」= 库里每一条别的 role 行（照抄竞技场），`type 2`（申请）回空，所以加/删/搜索/
同意流程全不做。`sent/pending` 存新表 `friend_energy`（v35，按天，写到对方行里，所以
独立 upsert），送/领次数走 `role_daily` key 6/7。两个有意的模型选择：**领取不改 `sent`**
（客户端会，但那会把「送过你的人」锁到明天），**领取不受 `kEnergyCap` 限制**
（+5 可溢出，否则新角色满体力永远领不到）。
真机：客户端**加载阶段**自己发 0x2db5（`TK_SceneLoading::initDataOnFrame`）→
`friend list type=1 role=1 rows=49` + `out=4102B`；原面板 `PM_LayerFriend` 在这个 build
**没有入口节点**（主城 CCB 里 `onFriendClick` 的图没了），新工具
`tools/frida_open_friend.py` 直接 `create(true)` + `scene->addChild` 把面板挂起来，
截图 `artifacts/friend_real_panel_20261115.png`（`数量：49/30`，49 行头像/等级/战力全是
服务端数据）；送/领按钮原面板上点不动（`已赠送` 被 `写 信` 压住），所以闭环走自建面板
`tools/modules/friend.json`：`[ send ]` → `friend send role=1 target=2 status=1`、
`--expect friend_send` PASS，再 `[ list ]` 该行 `canSend=2`。
vs **254 ×2**（新增 30a–30e：22 字段、送出/重复/送自己/不存在三种拒、领取 +5 体力与
`canGive=0`、一键送/一键领的空批次、重读仍在）/ pc **180**（新增阶段 44：SIGKILL 后
「已送」还在、pending 只能领一次）。

**批 5 切片 2（2026-11-15）：世界聊天最小切片**（服务端全通，客户端原面板待收编）。
`cs_talk_world 0x3139`（`u8 channel, string text` → `0x313a u8 status`）+
`cs_talk_recent_list 0x3140`（`u8 channel` → `0x3141`）；**`0x3141` 同时是广播帧**，
一次发言就把整个环推给所有在线会话（tick 线程直写，<100 ms），环在内存里
（20 条、不落库、schema 仍 v34）。拒绝码 `2 空 / 3 超长(>120) / 4 频道非法 / 5 公会频道无公会`。
真机：`--press world` → `talk channel=1 role=1 len=26 ring=2` + `broadcast direct=1`，
另一个账号读环拿到 `vsh11106 pkqunion 'hello from the real client'`（121/121 字节）。
vs **249 ×2**（新增 29a–29d）。两个自己造的坑值得记：timed writer 收的是**整帧**
（裸 payload 会让客户端流错位、`cs_talk_world` 永远超时），以及回包路径已经在
`write_lock` 里、`write_all` 不能再取同一把非递归锁（第一版直接死锁在登录）。
客户端那张**世界文字面板**还打不开：主城气泡（设备 `1010,1810`）开的是
`PM_LayerRoomChatMain`（语音房），`PM_TalkDataSource` 没人实例化，`0x3141` 到客户端后
因无 handler 被丢；要收编得先让客户端自己 `createWorldMsgPanel`。

模块 2 的**渲染侧已在 2026-11-13 补验**：主城入口是 **805 种植园建筑**（不是
`type=401` 的图标），把 `homeland_build` 的 server type 2 升到 1 后建筑亮起，
点进去后六条 0x4exx 回包全部被 `frida_module_host.py --module farm --expect` 截到
（`M22` §4.2 / §5.3）。同时修了两个真机阻塞：`cs_homeboss_info` 0x3d55 的 stub 回包
会让 `PM_HomeBossImage::getCard()` 空指针崩 GLThread（现在 `ShouldAnswer` 静默），
以及 `tools/modules/farm.json` 的 handler 偏移漏减 0x100000。
模块 3 龙穴的渲染侧在 **A15（2026-12-18）已验**：此前记录的「客户端没有可走进去的门 /
CCB 成员未赋值」已推翻——真实入口 `时空要塞(0x2c4) → 巨龙遗迹 → 进入战场(540,1958)`
经 0x3a23 → pre-push 0x3a12 → 0x3a24 直接打开 `PM_LayerDragonMain`；旧崩因是线缆
`targID=100+nature` 让 `init` 的 `(targID-1)` 槽位索引越界，改为 `targID=nature=1..6`
后无 SIGSEGV。协议 0x3a1b / 0x3a26 / 0x3a2a / 0x3a13 / 0x3a2f 仍全部 `--expect` PASS
（`M23` §5.3、§7）。

**2026-11-13 M24 入口切片**（`M24_GUILD_PLANE.md`）：补了三条客户端在加载/开页时
就会要、之前只有短 stub 的帧——公会探测 `cs_family_get_info` 0x3405 → 0x3406
（`noUnion=1` + 完整 `PM_FamilyInfo::update` 75B）、飞机阶梯
`cs_carlos_info` 0x39d7 → 0x39d8（3/0/3/1/0/0/0/0，19B）、龙穴面板入口
`cs_carlos_relic_self` 0x3a23 → 0x3a24（68B，附带 0x3a12 五岛 pre-push）。
真机上主城公会按钮从「等级:0 公会」变成「公会」，点开时服务端收到 0x3409 + 0x33f9；
公会飞机页 `PM_LayerUnionPlaneSign` 能渲染（龙穴报名页 + 4 个装备槽 + 22 架飞机图标）。
**龙穴面板**当时记录为 `init()+780` 崩（误判为 CCB 成员槽 null）；A15（2026-12-18）
查明是旧线缆 `targID=101..120` 导致 `(targID-1)` 越界，改 1..6 后真实飞机页入口直接
打开并渲染（`M23` §7 / `M24` §4）。
第三个模块**没有改宿主逻辑**：`frida_module_host.py` 只补了 `decode` 的 `u64` 类型
（第一版把 `maxHp` 读成 0 且整帧错位，见 `M23` §5.4）。

下一步按「一个模块 = 一个 `tools/modules/*.json` + 一组 handler」继续推：

1. ~~进一次家园场景~~ **2026-11-13 已完成**：入口是 805 种植园建筑，灰掉是
   `homeland_build` type 2 = 0，不是 `vip=1`（客户端不解析 functions 的 vip 属性）。
   用 `cs_home_build` 0x5143 升到 1、静默 0x3d55、修 `farm.json` 的 handler 偏移后，
   六条回包全部 `--expect` PASS。细节与真机日志在 `M22` §4.2 / §5.3。
2. ~~龙穴剩下的帧~~ **2026-11-13 已完成**：激活 0x3a1a → 0x3a1b（`status + 岛屿
   updatePart`，未知 id → status 2）、角色详情 0x3a25 → 0x3a26、岛屿详情
   0x3a29 → 0x3a2a（两个客户端 parser 都是空 stub）、攻击后广播 0x3a2f
   `sc_carlos_relic_update`（共享岛行 + 攻打/伤害，发给所有登录会话），以及
   **大 boss 行**：nature 6 改用 `targID 6`，0x3a11 后补一条 0x3a2f 把
   `bigBossEndTime` +0x184 初始化成当天结束时间。大 boss 仍共用普通岛的
   100000 血池/攻击公式，没有独立 `PM_NodeBigBossPoint` 实体或阶段切换
   （`M23` §4.3）；入口/渲染仍受 §4.1 的公会飞机页限制。
3. **家园剩下的小尾巴**（非阻塞）：0x4ef6 的 `PM_RewardView::readRewardTemplateValue`
   奖励尾巴（收获弹窗）、0x4ef1 地块解锁（**要先改 get_info 的下发形状**，见 `M22` §4.1）、
   朋友家园 0x4eef/0x4f04、合成 0x4f05/0x4f09/0x4f0b、守护精灵与交配 0x4ef9/0x4efb。
4. ~~**宝典残留**~~ **已完成（A9，2026-12-18）**：0x5AAD/0x5AAE 详情红点 + 推送
   0x5AAC/0x5AB5，schema v36，真机验（`M20_GERBOOK.md` §5.7）。
5. ~~M24 公会/飞机~~ **2026-11-14 切片 2–5 已完成**：公会落库（v33 `guild` /
   `guild_member`，七条 `cs_family_*`）+ 飞机状态机（v34 `karos`，`0x39d1/0x39e8/0x39ff`），
   vs **242 ×2** / pc **175**，规格 `M24` §8–§11。飞机线已收口：真机 `PM_LayerKarosMain`
   里飞机精灵飞过去、落地占矿、`资源：x/3000` 按秒涨、60 s 到点回落。剩下两条都是**入口与
   深度**，不再是帧：(a) ~~真机点公会创建页~~ **2026-11-15 已完成**（`M24` §12）：
   面板、按钮、落库、重启全通，卡点是 SDK 浮层与客户端敏感词表，不是服务端帧；
   (b) 飞机技能/升级（`0x3a08`/`0x39d3`，协议可先做）。
   龙穴面板已由 **A15（2026-12-18）** 从真实飞机页入口打开并渲染，不再是入口债（`M23` §7）。

家园与龙穴都已收口（`M22` §4.2 / `M23` §5.3），公会/飞机在协议层也收口了；
之后按 `PLAN_B.md` §3 进批 5 联机：**真实竞技场 PVP 已落地**（2026-11-15，见 §1 末，
`M13` §4.2），世界聊天（含客户端原面板 L2，`M25_CHAT.md`）和好友/送体力也已落地，
**飞机赛季排行榜已落地（2026-11-15，`M26_RANK.md`）——批 5 的四个切片全部收口**。
排行榜这一项此前只有一个词、没有规格；查清后按「原面板 + 原命令 + 真实数据」做的是
飞机赛季榜（全服角色榜在这个 APK 里没有面板，属于新功能，未做）。
**三个已知残余**（都不阻塞路线）：

1. ~~图鉴面板入口~~ **已完成（A8，2026-12-18）**：根因是 HUD 被 `initSelectGer` 藏起，
   补 HUD reset 后主城 `(95,1182)` 直接打开原图鉴（`M17_POKEDEX.md` §4.6/§5.7），
   不再需要修「冒险」入口作为前置。
2. 训练师页「转生」按钮的 click 还没在真机上点到（入口 tab 没定位到），转生本身也只
   涨 `role_rank`，没做「等级归 1 + 上限 +300」（`M19_TRANSMIGRATION.md` §5）。

侦察入口（不要猜、不要播材料试）：

```bash
# 1. 先查命令号与处理函数
python3 tools/proto_extract.py --code reverse/code --cmd 0x28fc   # cs_ger_second_transmigration
# 2. 再读可读代码（反编译产物；类名 = 目录名）
cat reverse/code/readable/TK_GerManager/cs_ger_second_transmigration.c
ls reverse/code/readable | grep -i "ger_rank_god\|supergeneral\|godforge"
# 3. 表在 reverse/work/decoded_xb/xml/ger_intelligence/ 这种 TSV 里找
```

**批 3（宝典）的入口比对图鉴干净得多**：`PM_NodeGerHandBookEntry`（主城底栏
`(241,1938)`）真的会 `PM_GerHandBookInterface::create`，所以「能不能进面板」不需要先
解决；先按 `tools/proto_extract.py --cmd 0x5AA1` 把 `cs_gerBook_info` 一族 10 条的布局
读全，再照 `M17_POKEDEX.md` 的做法先只读、再领取。

### 5.0.B 客户端代码还原（流水线已通，长杆在跑）

**目标改了**：改 APK 不是目的，**拿到客户端的代码**才是。所以不要重写客户端
（那是用人类时间重造 51,639 个方法），而是把 `libgame.so` 反编译出来。
依据与实测数字全在 `reverse/CODE_MAP.md`，几条结论抄在这里：

- 88,395 个 `STT_FUNC` 符号（88,024 带 `st_size`）、2,771 个 `PM_*`/`TK_*` 类、
  51,639 个方法、876 个 `Layer`/`Scene`。反编译 **246 ms/函数**，全库
  ≈5.8 CPU 小时（4 线程 ≈1.4 h）。产出约 0.6 GB 可读 C。
- 流水线：`-import -noanalysis` 建持久工程（`reverse/ghidra/`，已 gitignore）→
  `tools/elf_symbol_sizes.py` 导长度 → `ghidra-scripts/DecompileAll.java` 批量
  反编译 → `tools/decompile_index.py` 用已有的 91,995 条 demangled 表把名字换回
  真名（未命中 0），落到 `readable/<Class>/<method>.c`。
- **坑（都已写进 CODE_MAP §4）**：`st_size` 表必须以 Ghidra 地址为键
  （`imageBase 0x100000 + st_value`），否则**静默命中别的符号的长度**；
  `pkill -f analyzeHeadless` 杀不掉分析，要 `pkill -9 -f ghidra.Ghidra`
  （本轮真出现过两个分析同时改一个工程）；`-noanalysis` 出来的名字是 mangled。

**第一个战果：① 那一刀已经齐了。** 完整分析 900 s + 全库反编译 350 s 之后，
`reverse/code/readable/TK_GerManager/` 里三个函数的布局一次读全：

```
调用点  PM_NodeGerIntelligence::onDetailClick      ← 「详情」按钮
0x2902  in : u64 gerUID
0x2903  out: u64 gerUID, u16 n,
             n × { u8 slotIndex, u8 type(服务端 id), u32 value }
属性数组在 GerData+0x120；type 由 PM_DataHelper::serverAttrToClientAttr 映射
（30 对静态表，已 dump：2→1 3→2 4→11 … 61→34 62→35）
```

`TK_ZItemAttribute::Read` 只读 3 个字段（6 字节/条），代码在
`readable/TK_ZItemAttribute/Read.c`。**所以下一步就是照这个实现 0x2903**，剩下唯一
要确认的是 `getGerDataByUID` 返回 0 时的分支（`lVar2 + 0x120` 就是那个
`fault 0x120` —— 客户端对未知 gerUID 没有保护，服务端必须永远回一条合法的 ger）。

**流水线已完工**（不是"在跑"）：完整分析 900 s / 全库反编译 350 s / 91,819 个函数 /
326 MB 可读 C / 6 个失败 / mangled 未命中 0。增量重跑
`bash tools/decompile_all.sh <类名>` 只要几秒。
**协议表也自动化了**：`tools/proto_extract.py` 8 秒出全表——1,255 个请求 /
1,416 个应答 / **1,122 对完全对上**；拿真机验过的 14 条交叉核对，13 对 1 错
（错例 `0x2975`，层级 `onServerMsgRecv` 抢了全局的，限制写在 `CODE_MAP.md` §7）。
**所以"一条命令一个会话"的节奏已经结束**：先 `--cmd 0xNNNN` 出布局，再写服务端。
**下一步顺序**：`sc_*`/`cs_*` 布局 → `TK_RoleData` 字段偏移 → 各 `PM_*Manager`
数据模型。模拟器/frida 从此是**回归验证**，不是唯一信息来源。

### 5.0.A 客户端侧自建 UI（**已完成**，工具 `tools/frida_dev_panel.py`）

**为什么它排在所有面板前面**：现在每个切片的验证成本 = `pkill` + 2–3 分钟冷启动 +
截屏 + 猜坐标 + 撞上死按钮，坐标表已经攒了二十几条。面板做出来之后，
`vertical_slice` 能发什么就能**在屏幕上看到什么**，不再依赖客户端有没有那个入口。
规格与符号表：`CLIENT_HARNESS.md` §8（已经验过，不要再反一遍）。

已确认能做到（真机，`CLIENT_HARNESS.md` §9 有完整记录）：

- 画 label / 中文（`hyxzyj.ttf`）/ 从场景树读回验证 / 拆干净；
- **可点击**：`CCMenuItemLabel::create(label, NULL, NULL)` + hook
  `CCMenuItem::activate()`，用 `this` 比对 item 指针——不需要造 C++ 成员函数指针；
- **可翻页**：`[up]/[down]` 改窗口偏移，`log.slice(page*6, page*6+6)` 与屏幕一致；
- **自拼帧发包**：`operator new(0x40)` + vtable `base+0x28f78b0` + `req+0x18` SerBuffer
  + `req+0x20` 期望应答 → `SocketClient::Send`。**不要调管理器的 `cs_*`**（多数没有
  导出 `getInstance()`）；
- **读回包**：`SerBuffer` `+0x08` 数据起点 / `+0x10` 终点 / `+0x20` u32 读位置，
  在 handler 入口 peek 就是 payload；**线路是大端**。

下一步（批 4 真正要做的）：把这块面板变成**模块骨架**——一个 `CCScrollView` 或
分页列表 + 一组下发/提交按钮 + 自己的命令号。判据仍按 `PLAN_B.md` §2 的 L2。

### 5.0.0 M16 任务（切片 1–5 已收口，下一步：招财 / 活动中心 / 充值）

规格全在 `M16_TASK.md`（§2 是反编译证据、§2.7 是日常计数器与 0x2976 的来历、
§2.8 是世界首领时段与 `PKQ_DAILY_CLOCK`、§2.9 是 0x4E8C 推送与门控、§3 服务端
模型、§5 验收），别再反一遍。

- 切片 1：`0x4E87 → 0x4E88` 六段（main/daily/achievement/union/wor/positive，
  每段 `u16 n` + `n × {u32 id, u8 status, u32 value}`）+ `0x4E89 → 0x4E8A`
  `{u8 type, u32 id, u8 status, u16 n, n × p_rewardValue}`；状态
  **2 进行中 / 3 可领取 / 4 已领取**（1 = 可接受、0 非法）。
- 切片 2：活跃度宝箱 = `xml/task` 70001–70020（条件 2222 读背包 20038），
  **领盒子就是 `cs_task_operate(2, 盒子行)`**（点盒子只弹预览）；`type=2` 的领取
  按 `task.day` 跨天失效。
- 切片 3：条件 `131` 买体力 / `145` 消耗钻石读 `role_daily`（v24，只存当天）。
  **成组道具同步已拆帧**：新堆走 0x2975、已有堆走 **0x2976**（`u16 n + n×(u64 uid,
  u32 number)`）——0x2975 会往客户端背包数组里重复 append 同一个 `ItemData*`，而
  `getItemEntityCount` 是数组累加，活跃值会翻倍（真机实测 290/600 vs 145/200）。
- 切片 4（`eda89c7`）：`3004`/`3003` = 12:30–13:30 / 20:00–21:00 的一次世界首领
  挑战。`OnNanmFight` 用 `LocalMinuteOfDay` 判半开窗口 `[start, end)`（13:30 /
  21:00 整点不算），命中才写 `role_daily(key=3/4)`；行只把计数器读回来，所以
  **判在打架当下、不是列表刷新时**。`PKQ_DAILY_CLOCK=HH:MM` 只钉时分（日期照旧
  来自宿主时钟），非法值打一行警告并退回真实时钟。8 行 = 40019/40020/40033/
  40034/40047/40048/40065/40066，共活跃度 65 + 400 万金币。
  真机：`PKQ_DAILY_CLOCK=12:45` 冷启动 → 世界BOSS `挑战` → 服务端 `nanm noon-window
  challenge ... minute=765`、`role_daily=(20261111,3,1)` → 冷启动客户端（任务数据
  缓存在 `PM_TaskSystemInterface`，不冷启动看不到新状态）→ `任务`/`每日任务` 前排
  四张「12：30～13：30挑战一次世界首领 / 可提交」→ 逐个领取 → 卡片「已完成」、
  顶栏 `114.51千→2.11百万`、`活跃值: 320`、库 `item 20038=320` + `task` 四行
  `(4,1,20261111)`；最后 `pkill` + 干净 env 冷启动复验 320。
- 切片 5（`e5b440c`）：**0x4E8C `sc_task_notify_change`**（布局/两个客户端 handler/
  门控见 `M16_TASK.md` §2.9）。五个计数器出口各推一帧：世界首领时段（只推命中
  窗口的四行）、竞技场（`2011`）、买体力（`131`+`145`）、钻石出口（`145`：道馆
  买次数 / 钻石商店 / 补签 / 钻石鼓舞）、领取后（20 个宝箱行）。真机在 12:45 打
  一场后 **没冷启动**就开 `每日任务`，四张 `3004` 已是 `可提交`；领 40065 后面板
  当场变「已完成」且紧跟 `push cmd=0x4e8c out=185B`。**顺手修的 bug**：日常行隔天
  重领时 `RecordTaskClaim` 不重写 `task.day`（守卫只看 `status != 0`），于是
  `EvaluateTask` 明天又算可领、每天无限领；现在 `daily` 行只要 `day != 今天`
  就覆写（persistence 阶段 28 加了「重领后 day = 今天、第三次领被拒」）。
- **下一步（性价比最高）：剩下慢的日常 type 只剩 14 个**，按「要多少活」分三档：
  1. `2012` 招财 / `130` 活动中心领体力 / `140` 充值 —— 要做对应面板的命令。现成的
     线索：这三个都在运营活动子系统 `TK_MoneyEevntManager` 下（`cs_activity_get_list` /
     `cs_activity_info(activityId)` / `cs_activity_draw(activityId, index)` /
     `cs_activity_energy` / `cs_role_get_energy(u8)`），面板入口是主城右上
     `PM_NodeActivityEntryAll`（点一下会同时发 `cs_idolking_info` 0x4971 /
     `cs_gerPark_time` 0x5A45 / `cs_punch_info` 0x5CF9 / `cs_evilIrrupt_time` 0x5E25，
     全是零值桩，所以面板是空的）；招财的槽位是 `TK_MoneyEevntUnit`
     （`setAlreadyDrawTimes`/`setCanDrawTimes`/`setGold`/`setCoin`）。先把
     `xml/p_activity*` 类配置表认出来，再决定做哪一个个。
  2. `125` 膜拜 / `600` 家园种植 / `601` 家园首领 / `900`–`950` 龙穴·双子·排位 /
     `3009`·`115` 好友体力·符文 —— 玩法在本服务端完全不存在，收益最低。
- **图鉴收藏（M17）切片 1+2 已落地**（`ace2c88` + 本轮；规格 `M17_POKEDEX.md`，细节都在那里）：
  - 0x2D59 → 0x2D5A 回**两条** `p_collect_unit`（1001 普通 / 2001 闪光，都是跨五页的箱子）
    + `u16 m + m×u8` 四个标记；0x2D54 → 0x2D55 回 `u8 tag` **回显** + `n×p_ger_manual_unit`
    + 该 tab 的**两个**宝箱行；
  - 0x2D5B → 0x2D5C：`u32 rewardid`（= `p_collect_unit.taskID`）→ `u8 status`
    （1 成功 / 2 未达成 / 3 已领 / 4 未知）+ 仅成功时跟奖励行（打包同 `sc_task_operate`）；
  - 0x2D57 推送 `sc_gather_manual_update`（按 `taskID` 就地合并，公共箱子推不到）；
  - schema **v27** 的 `pokedex_claim`；`xml/pokedex_reward` 12 行 → 六个箱子
    （1001 = 五页并集，1002–1006 按 area、2001 组是闪光的同一套）。
  **四个容易犯的错**：① `p_collect_unit` 的线序是 `taskID, finish, state, type, tag`；
  ② `0x2D55` 必须以 tag 字节开头（否则客户端拿 `n` 的高字节当 tag，索引到
  `manager+0x10` 后直接 return，五个 tab 全空）；③ 这个列表里**不能放
  `ger_handbook_task` 的行**——那 83 条是宝典的，图鉴面板会把第一条当箱子 id 去查
  `pokedex_reward`；④ 客户端进度条的分母（公共 `manager+0x70`=346、per-tab
  `manager+0x48/0x5c` 恒 0）我们填不了，判据是领取状态不是进度条。
  **剩下的缺口**（`M17_POKEDEX.md` §4）：面板入口（`PM_LayerPokedex::create(1)` 只在
  `PM_LayerCampaign::onGerClick/onLightGerClick`；主城 `(241,1938)` 是**宝典**）、
  转生形态（目前只认基础形态 bit0）、宝典那 10 条命令（批 3）。
- 再之后才是**转生**（唯一卡住道馆 11–16 章的东西，没有规格，先花一个会话反编译
  `ger_rank_god` / `supergeneral` / `cs_item_god_forge` / `PM_LayerGodForge`）。

### 5.0 M13 竞技场（13.1–13.3 已收口）

**13.1 对手列表**（`c8bce43`）+ **13.2 开战**（`f2b2d28`）+ **13.3 竞技场商店**
（`9c0e0ad`），规格全在 `M13_ARENA.md`（§3.2/§3.4/§4.1 是逐字段反编译 + 服务端
模型，别再反一遍）：

- `0x2A31 → 0x2A32`：`u16 当前排名, u16 count, count×9 字段, u16 历史最高`；
  面板出 5 个阶梯 NPC + 自己那行。
- `0x2A34 → 0x2A35`：`u8 status, u16 flag, structDatas, u16 新排名,
  u32 竞技场奖章, u32 徽章, u32 reward`；status 2/3/4/5/6 各有文案；
  兵表不能空（`WriteStructDatas`）。
- 次数：`pvp_day/pvp_used`（v17，每天 15）；胜 = `pvp_rank=对手排名`、
  `pvp_best_rank=min`，败不动；奖励 = `100×等级` 徽章 + `20×等级` 奖章
  （`role.badge` / `role.pvp_point`，v18）。
- 回包后推 `0x2784`：`剩余次数` 实时；`当前排名/历史最高/列表` 要退出重进面板。
- **13.3 商店**：零新协议——面板的 `商店` 就是
  `PM_LayerCommonShop::create(20000)`，`购买` 走同一个 `cs_shop_buy`（0x29D0）。
  `xml/shop/shop` 20000 的 30 个商品全是 `MoneyType 11`，所以服务端只在
  `OnShopBuy` 里加了一个 `pvp_point` 分支 + 在 `PushCurrency` 里加一帧
  `0x27C3`（`u32 → +0xa0`，商店右上「拥有」靠它刷新）。

**真机已知的两个客户端毛病**（服务端改不了，别再追）：

1. **失败必现假弹窗**「2000 ➡ 0 提升了2000名」——`p_result_ranking+0x10` 只在
   win 时写；胜场弹窗是对的。
2. 结算页 `确定` 命中区在 y≈1580；点到 `阵容对比` 会 `setWillShowLayer(4)`，
   回主城时 `onChangeLayer(306)` 空数组 SIGSEGV（tombstone_23）。

**下一个可做的**（按性价比，细节在 §5.0.0）：图鉴收藏/宝典 → 转生（打开道馆 11–16
章，需 `ger_rank`/`superger`）→ 13.4 免费挑战/等级查询（45 级才开，低优先）→
动作流。日常条件里只剩招财 `2012` / 活动中心 `130` / 充值 `140` 与几个没玩法的
（家园/龙穴/好友），见 `M16_TASK.md` §4。
~~任务宝箱~~ **已做**（规格 `M16_TASK.md` §2.6）：盒子不发新命令，预览里
「领取」就是 `cs_task_operate(2, 盒子行 id)`；活跃度 = 背包 20038；schema **v23**
加 `task.day` 让日常跨天重生。
~~任务切片 1~~ **已做**（规格 `M16_TASK.md`）：`cs_task_get_info` 0x4E87（六段
main/daily/achievement/union/**wor**/**positive**，每段 `u16 count` + 9 字节记录）+
`cs_task_operate` 0x4E89（`{u8 op, u32 taskId}` → `{u8 type, u32 taskId, u8 status,
u16 count, count × p_rewardValue}`）+ 条件只认 `300` 等级与 `104` 通关整章 +
schema **v22**（`task` 表只存已领的行）。
**两个反直觉的坑**（已写进规格）：
1. 状态字节**不是** 1/2，而是 **2 进行中 / 3 可提交（可领取）/ 4 已完成（已领取）**；
   1 = 可接受（接任务）、0 是非法值（每日页显示「未知状态」，成就页却因为落在
   CCB 默认态而画出一个可点的「领取」按钮）。第一版按「1 = 可领取」写完，真机上
   恰好是反的——用 `PKQ_TASK_PROBE=lite` 把五个值摆在同一屏才看出来。
2. `sc_task_get_info` 的六段里第 5 段是 **wor**、第 6 段是 **positive**（早先记的
   「positive/wor」是反的），依据是六个 CCArray 偏移（`+0xa0/+0xd8/+0x68/+0x110/
   +0x180/+0x1b8`）与 `getTaskCountByType @0x1bfa954` 的 type→数组表。
~~每日签到切片 3~~ **已做**（上面 `29e1a48`，规格 `M15_DSIGN.md` §7）：7 天箱 /
月奖 / 喂养三条命令 + schema v21；剩下的只有老虎机/筹码（性价比最低）和月奖的
精灵（`gertypeid` 是 supergeneral，等转生模块）。
**顺带修掉一个跨切片的 bug**：`p_rewardValue` 的 **6 = 道具、7 = 精灵**（旧文档把
7 写成道具），道具按 7 发时 `0x420D/0x420F` 的奖励弹窗只有「获得 *1」+ 空格子，
改 6 才显示名字/图标——补签（切片 2）与签到（切片 1）的道具奖励也被这一改修好。
~~购买后的背包刷新~~ **已做**（`d2be3b2`：`0x2975` 增量帧，规格
`PROTOCOL_REAL.md`「追加五」）；`0x2984` 永远不要拿来刷，它会清空整个 `ItemData` 表。
~~邮件线上产出渠道~~ **已做**（`c6d3c9f`，M10 缺口 7）：竞技场每日排名奖励（13.5）
与世界首领赛季结算都改走邮件，`World::DeliverMail` 也能寄给**离线**角色
（`Repository::InsertMail`）。规格 `M10_MAIL.md` §7；发邮件前先想清楚两个坑：
`GrantRewards` 现在把 `20006`/`20041` 当货币（不进背包），且 `arena_daily.day`
同时是“结算已做过”的标记（写成今天 + `used = 0` 才是幂等的）。
~~世界BOSS 勇气鼓舞~~ **已做**（M14，`M14_NANM_BUFF.md`）：`cs_nanm_buff` 0x3075
`{u8 tier}` → 0x3076（**status 1 = 成功**，2/3 是文案）+ 推 `0x3088 {u16 percent}`，
`role.nanm_buff_percent`（v19）同时填 `sc_nanm_open` 的 `+0x4a`（已鼓舞）和 `+0x4c`
（百分比），伤害 `× (100+percent)/100`，赛季翻篇清掉。三张卡的价格/百分比是 CCB
里写死的（金币 3000→+1%、钻石 98→+5%、钻石 980→+30%，各送徽章 100/1000/10000），
用 `frida_ui_text.py` 读出来就能对。**顺带修了** `RollNanmSeasonIfDue` 的 tick 翻篇
不写回 `end_time`（原来重启会再翻一次，把新赛季榜单和刚买的鼓舞一起清掉）。

### 5.1 已完成（**不要重做**，只差两张截图）

**state 4 领奖**（`b858daa` + `85f0772`）：

- `PKQ_NANM_STATE=4` 让 `sc_nanm_open` 报 state=4 且 `+0x70=3`，面板渲染
  「距离领奖结束还剩」+ 金光宝箱（state 4 分支 `0x1de8b8c`）。面板只渲染一次，
  **必须冷启动**。
- 赛季倒计时来自 `sc_nanm_open` 的 `+0x6c`，现在读的是库里的 `end_time`，
  重启不再回到 59:59（`PKQ_NANM_RESET=1` 强制翻篇，给下个赛季计时）。
- 点宝箱 = `TK_NodeNanMan::OnGetRewardClick @0x1de3628` → `cs_nanm_get_reward`
  **0x30A4**（无参数），把期望回应 0x30A5 写进 `SocketRequest+0x20`。
- 回应由节点跳转表（`0x23fbf44`，index = cmd−0x3072，`0x34` 项）落在
  `0x1de9a88`：**`u8 status` + `u16 图标数` + 图标记录**。
  status 1/2 = 成功（2 会先弹文案 60000064），3/4/5 = 60000065/66/67；
  **count=0 也会弹 `TK_LayerRewardMore`**。
- 图标记录 = `u8 type` + 按 type 分支的字段（`0x1de9e98` 上 switch 1..7）：
  **type 1 = 金币**，客户端把 id 固定成 `20007`（`0x1de9f00`）再读一个 `u32`
  数额。服务端现在就发 `type 1 / 5000`。
- 服务端发 `kNanmRewardGold=5000`，按 role 幂等；重复领取回 `1 + 0`（不给图标）。
- **真机已验**：宝箱可点、弹窗「恭喜主人获得」、金币 1000→6000。
- **未验**：图标格里是否真的画出金币（协议断言 `type=1 amount=5000` 已过）。

**战报 0x307D**（`a228a9c`）：帧格式
`u16 bossLevel, u32 gerTypeID, u64 bossMaxHp, u16 harmCount,
{string name, u64 harm}×N, u16 luckyCount, {string name}×N, u32 interValSec`，
解析器 `TK_EventManager::sc_nanm_last_info_win @0x1c69cd0`。

- **`ResponseCommandFor` 只特判 0x28A1 → 0x28BB**，所以 0x307B 不能靠 request+1：
  必须 `ShouldAnswer()` 静音 + handler 自己 `QueuePush` 0x307C/0x307D。
- 静音会连带吞掉队列里的推送，已把推送抽成 `flush_pushes()`（`main.cpp`）两条
  路径都调。
- 真机：`vsh11106 / 总伤害:123.45千（12.35%）`，百分比 = harm / bossMaxHp
  （这张图是伤害还写死成 123456 时截的；现在数字来自战斗引擎）。
- 请求 0x307B 带 **4 字节** payload（当前忽略）。

**当前排名**（`42d048c`）：`cs_nanm_open` 后紧随 hp_sync push `0x3082`
（`u16 rank, string name, u64 harm`）；节点侧 `0x1de6184` 只重排文本。
现在是**真实名次**：`1 + 伤害比自己高的角色数`（并列同名次），不再是写死的 1。

**贡献榜**（本轮）：服务端把 `nanm_damage_` 换成
`nanm_ranks_`（role → 名字 + 累计伤害）+ `nanm_last_hitter_`，`0x307D` 发
「最近出手的角色」+「按伤害降序的前 10 名」，`幸运奖` 发没进前 10 的参与者
（按 role id 取前 10）。

- **格子映射已量出**（真机三条探针，`PKQ_NANM_REPORT_DEMO=1`）：
  harm 列表**第 0 条 → `最后一击`**，第 1、2…条 → `贡献第一`、`贡献第二`…；
  客户端**不排序、不去重**，所以顺序必须服务端给。
- `lucky` 名字列表 → `幸运奖`（表格裁在框里，第 11 行以后看不见，要验得少发行）。
- 假数据探针：`PKQ_NANM_REPORT_DEMO=1` 时发 `<本角色>`/AAA/ZZZ 三行 + `LUCKY1`。
- **真机（本轮）**：`最后一击 vsh11106 / 总伤害:992（0.10%）` —— 992 是战斗引擎
  算出来的（旧版固定 123456），而且这一帧是在**服务端重启之后**取到的，
  榜单来自 `world_boss` 表。

### 5.2 真正剩下的

**结论先行（2026-11-09 真机）：本客户端（fix28 = fix12 + `--m6/--m6b/--m10`）
里「副本 / 星级宝箱 / 章节宝箱 / 扫荡」这条链的 UI 进不去**，所以这四项只能停在
协议级断言。证据在 §5.2.3；campaign(`cs_xbattle_*`) 仍是备选路线。
**道馆已经走通第一步**（§5.2.4 / `M11_DOJANG.md`）：`剩余扫荡次数:3`，枯叶道馆
卡片可点（`挑战`），点它服务端能收到 `cs_battle_dojang_fight`。下一步是它的
切片 2（开战 + 通关落库 + 解锁下一章）。

1. ~~补一张真机图：金币图标~~ **已拿到**（`state 4` 冷启动 → 点卡 → 面板上直接
   弹出「恭喜主人获得 / 金币*5.00千 / 领取」，`0x30A5` 的
   `u8 status, u16 count, u8 type=1, u32 amount` 就是这么渲染的）。
   同一张图上还有 state 4 面板的「距离领奖结束还剩 00:09:34」。
2. ~~`当前排名` 拿不到图~~ **已拿到**（`state 2` 面板：`Lv:10 / 992/1.00百万 /
   累计伤害 / 全体加攻+0% / 未鼓舞 / 挑战 / 自动挑战 / 当前排名`）。
   真机还顺带验了真伤害：结算 `造成伤害: 992`，再打一场面板血条 `992 → 1.98千`。
   （这两张图是血量池还写死 1,000,000 时截的；现在 `NanmMaxHp()` 表推导出
   **20,340**，面板那行会变成 `xx/20340`。）
3. ~~世界BOSS 新数值缺真机图~~ **已拿到**（`932fa4e` 之后）：冷启动进面板 →
   挑战 → 结算 `造成伤害 992` / 金币 `99`（库 `role.gold 5599 → 5698`）→ 回面板
   `992/20.34千` + `累计伤害:992 4.87%`，关掉再开一次仍是 992。血量池
   `NanmMaxHp()` = `ScaleStat(986, 10) × 12 = 20,340`，奖励 `伤害/10`，回包
   `+0x64=0`。那一轮还发现启动日志有 `season ended, board reset`：翻篇后血池
   归零，所以「第一次进面板是 0」是对的，不是 bug。
   （下面的 3/4/5 是旧编号，别再当顺序看。）
3. ~~阵型星级更大~~ **已做**：阵型宝石 `3105`(Star 1) → `3503`(Star 5)，
   真机 队伍 → 布阵 的「有效星级: 1 → 5」。再往上只能靠多只精灵占满 4 个槽位
   （`formation_effect.stypneed1 = 4`）。
4. **战斗过程还是假的**：下发的 `structDatas` 仍是 `actionCount=0` 的
   “一帧秒杀”，客户端不播动作（结算页右上角「第1回合」是静态文本）。要做成
   逐回合动画得把 `BattleResult::log` 编成 action 流，客户端 action logic 是
   空 stub，风险高。
5. **M7 后续**：见 §5.3。

### 5.2.1 教训：面板“关不掉”是我们自己的 `0x3082` push 干的

上一轮把「当前排名」错当成 `0x3082` 推送，导致**每次 `cs_nanm_open` 之后面板
立刻被换成战报窗**，于是“从试炼窟点卡只能到战报窗”被记成了一个客户端死胡同。
真相：

- `0x3082` 的 handler 是 `TK_NodeNanMan::sc_nanm_cur_info @0x1de6184`：
  `TK_Message::removeALLMessage()` → `TK_NodeHuLaoPreReport::create(2, false)` →
  `addChild`。**它是「弹战报」，不是排名行**，而且会把面板一起清掉。
- 真正的排名行是 `0x308B`：`TK_EventManager::sc_nanm_rank_sync @0x1c6a354`
  读一个 `u16` 写进 `TK_RoleData+0x60`，`TK_NodeNanMan::sc_nanm_rank_sync
  @0x1de68fc` 再用 `sprintf` 刷 label（payload 就一个 u16，没有名字/伤害）。
- 面板的命令跳表在 `0x23fbf44`（`u16` 相对偏移，`anchor=0x1de9a88`，
  `index = cmd - 0x3072`，共 `0x34` 项）。已解出的映射：
  `0x3076 sc_nanm_buff`、`0x307c/0x307d/0x307e last_info(_ignore/_win/_fail)`、
  `0x3081/0x3082 cur_info(_ignore/win)`、`0x3084 hp_sync`、`0x3085 harm_broadcast`、
  `0x3088 buff_sync`、`0x3089 stop`、`0x308b rank_sync`、`0x3090 fight`、
  `0x309a reborn`。
- 面板入口：`PM_ResearchInstituteInterface::createFunctionDialog @0x1de5c44`
  是唯一 new `TK_NodeNanMan` 的地方（`createEntryDialog` 建的是列表卡片）。

**结论**：以后判定「客户端坏了」之前，先确认最近几轮自己往下推了什么包——
这次是我自己把面板推死的，白追了两轮反编译。留了一个旁证：把 push 全关掉
（`PKQ_NANM_NO_PUSH=1`，已在修复里删掉）时面板能留住。

3. ~~阵型星级更大~~ **已做**：阵型宝石 `3105`(Star 1) → `3503`(Star 5)，
   真机 队伍 → 布阵 的「有效星级: 1 → 5」。再往上只能靠多只精灵占满 4 个槽位
   （`formation_effect.stypneed1 = 4`）。
4. **战斗过程还是假的**：伤害已经是 `ResolveBattle` 算的，但下发的 `structDatas`
   仍是 `actionCount=0` 的“一帧秒杀”，客户端不播动作；要做成逐回合动画得把
   `BattleResult::log` 编成 action 流（客户端侧 action logic 是空 stub，风险高）。
5. **M7 后续**：见 §5.3。

### 5.2.3 副本 UI 在本客户端里是「死按钮」（2026-11-09）

四条互相独立的证据，别再重复试：

1. `xml/functions` 的 page「下放功能按钮」里，**type 303 = 冒险（副本）的
   `enable/select/disable/activateccbi` 四个属性全是空串**（type 402 = 副本的图标
   `btn_index0_40.png` 在，但没有任何 interface 的 `getFunctionType()` 返回 402）。
2. `PM_LayerCommand::initFunctions @0x13fe9f0` 把 303 绑到成员 `+0x1d8`；那个节点是
   一个 `CCNode`，世界坐标 `(540,2119)`（底栏正中间），size 0、没有子节点、没有贴图、
   没有监听器。点它的结果是：服务端无包、logcat 无输出、面板无变化。
   同一次扫描里其余五个槽位都是有内容的：`+0x1c0`→301 主页 `(95,2119)`、
   `+0x1c8`→108 背包 `(282,2119)`、`+0x1d0`→306 队形 `(96,2119)`、
   `+0x1e0`→724 赛场 `(984,2119)`、`+0x1e8`→723 试炼窟 `(798,2119)`。
3. 直接调 `PM_FunctionManager::goFunction(303, nullptr)`（`getInstance @0x12b5370`、
   `goFunction @0x12b6558`）**在客户端里 abort**（frida 报 `abort was called`），
   而同一条路对 723 不 abort——303 的工厂分支/CCB 是缺的。
4. `unzip -l rxjlw_971_quickgame.apk | grep -i absolved` 一条都没有：
   `PM_AbsolvedEntranceWnd` / `PM_LayerAbsolvedIland` 的 ccbi 不存在。
   `gui_main_chapter*.ccbi` 那套属于 `PM_ChapterInterface`（章节详情页）。

> **2026-12-17 更新**：`cs_battle_info` 的 u16 实为章节 id（见 §5 与 `M8_DUNGEONS.md`）；
> 用 `tools/frida_open_chapter.py` 直开原章节地图后，`PM_LayerDungeonUnit` → 决斗的
> 真战斗与胜利结算已在原生 arm64 走通。
>
> **2026-12-18 更新（A7 已修）**：上面的「死按钮」根因不是 CCB 缺失，而是 fix28 把
> `PM_AbsolvedInterface::allowShow` 补成 `false`，导致 `bindEntry2Target(303, +0x1d8)`
> 不调用 `createEntryDialog`。`patch_client_loading.py` 删除该补丁并重生成
> `libgame_fix28.so` 后，`PM_AbsolvedEntranceWnd` 正常挂到主城底栏 `(540,2119)`，
> 原入口可直接进入章节岛 → 副本层 → 详情。

另外两条相关的实测：`functions.xml` 里 type 303 的注释就是「开放等级关系新手引导
触发…需要修改 tutorial.xml 的阶段12」，而 `tutorial.xml` 的 id=2 正是
「pos 指向【冒险】按钮」。所以新手引导第 2 阶段就是卡在这个死按钮上：
`TK_TutorialManager`（字段 `curTypeID+0x1c` / `statusID+0x20` / `skip+0x2c`）
在 `curTypeID=2,statusID=1` 时点它只发 `cs_role_log_guide_state(1)`，状态不前进；
按「跳过引导」后 `statusID=189`，按钮仍然是死的。

~~**顺带一个服务端缺口**：`cs_role_get_guide_state`（0x27A9）恒回 `u16 0`，
每次登录都从第 1 步重放引导~~ —— **已修（M12 切片 1，`f5af11e`）**：
`role.guide_state`（schema v15）存客户端报的标记（跳过 = 189），登录原样还回去；
真机两次冷启动验过（第二次不再弹「新的冒险开启了…」）。规格 `M12_GUIDE.md`。

### 5.2.4 道馆：**卡片已能点**（2026-11-09，M11 切片 1 已收口）

规格与证据全部搬到 `M11_DOJANG.md`（本文件不再复述）。一句话：

- `cs_battle_dojang_info`（0x27F5 → 0x27F6）已按真实布局实现：
  `u32 剩余扫荡次数`、`u32 今日已买`、`u16 n + n×{u8 章节, u8 状态}`、`u32 今日可买`。
  **没有第五块**（旧文档的「`+0x2c` openLayer 之后还有一块」是把客户端自己的成员
  当成了回包字段）。
- 状态语义：`1` = 未解锁（显示该行 `lockdesc`）、`2` = 可挑战（`m_pNodeUnPassed`，
  `挑战`/`扫荡` 在这层）、`3` = 已通关（`m_pNodePassed`）、`0`/缺项 = 什么都不显示
  （旧 stub 的现场，点击被吞）。
- **旧结论「`onResetWnd` 只跑一次」是错的**：`PM_LayerDojangMain::onServerMsgRecv
  @0x1465cc0` 收到 0x27F6 会重跑 `onResetWnd`，面板会重画。只跑一次的是
  `剩余扫荡次数` 那一行（只在 0x27FA/0x27FC 时刷）。
- **请求体是 1 字节**：`cs_battle_dojang_fight`/`_harvest` 发 `u8 chapterId`
  （`protocol.yaml` 写的 `int` 是错的），`_buy` 才是 `u32`。真机 `0x27f7 in=1B` 已证。
- 门槛：第一座道馆要 `xml/dojangchapter` 的 `unlockchapterid`（1006 = 普通第6章）
  整章通关，之后链式。演示库用 `tools/seed_chapter_progress.py --through 1006`
  把 27 个副本写进 `dungeon_clear` 即可打开（写入的就是 `cs_battle_challenge`
  会写的同一张表）。

**战斗已经通了**（M11 切片 2）：`cs_battle_dojang_fight`（0x27F7，body 是 **u8 章节**）
→ status 1 + `u8 章节, u8 状态(3)` + 奖励块 + 兵表块；通关落 `dojang_clear`
（schema v13）并解锁下一章。真机验：挑战 → 胜利页 + 两个碎片 → 确定 → 卡片变
`扫荡`；重开面板下一章变 `挑战`。

**切片 3 已落地并真机验（`b216cb7`）**：`cs_battle_dojang_harvest`（0x27F9，`u8 章节`）
只接受 `state == 3` 的章节，status 1 时客户端自己把 `+0x1c` 减 1、随后读一个
**被丢弃的 `u16`** 和一个 `TK_RewardData` 块；服务端先扣额度（`dojang_daily`，
schema v14，`day`/`sweeps_used`/`bought`，跨天自动回满）再发这一章的
`reward1/reward2` 并 `SaveRole`。真机：面板 `3` → 点 `扫荡` → `2` + 两个碎片弹窗，
返回再进仍是 `2`（重新发的 0x27f5 读的是库）。

**切片 4 已落地并真机验（`00c0372`）**：`cs_battle_dojang_buy`（0x27FB，`u32`）
带的是**买几次**；价格来自 `xml/allbuy` 第 1 行（`PM_BuyChanceManager::getCost`
@0x11f0fac，costType 20008 = 钻石，200/400/600，下标 = 今日已买）。真机：面板 `+`
→ 「请选择购买次数 / 消耗 200 / 今日还可购买 3 次」→ 购买 → 剩余 `2→3`、钻石
`10000→9800`；再买一次对话框自己变成 `400` + 可买 2 → 剩余 `4`、钻石 `9400`，
服务端 `0x27fb in=4B -> out=13B`。`dojang_daily.bought` 与钻石同一事务落库。

**道馆线 4/4 收口。下一个模块待选**（都要先写规格）：转生（才能打开 11–16 章）、
竞技场（`PM_WorldRankMatchManager`）、充值、逐回合动作流、邮件线上产出渠道。

### 5.2.5 `frida_ui_text.py` 已修好（`8240f66`），用它找坐标

```bash
~/pkq-venv/bin/python -u tools/frida_ui_text.py --depth 12          # label + tap
~/pkq-venv/bin/python -u tools/frida_ui_text.py --depth 12 --nodes  # 再加 PM_/TK_/CCMenuItem
```

输出末行带 `view=` 和 `window=`，坐标算法是
`device_x = win_x + ui_x*scaleX`、`device_y = win_y + frameH - ui_y*scaleY`
（本机 `frame=1080x2063, scale=1.6875, window=(0,145)`）。
**面板层不在 running scene 里**（试炼窟 / 道馆 / 世界BOSS 都是），所以
tool 只给主城那一层的坐标；面板里的按钮还是靠截图量（§8 有常驻坐标）。

### 5.2.2 教训：「累计伤害」只画一次

同一类坑的第二个样本。面板上

- **HP 条**（`992/20.34千`）由 `TK_NodeNanMan::sc_nanm_hp_sync @0x1de6ac0` 实时重画，
  读 `data+0x50`；所以只推 `0x3084` 就能让它变。
- **累计伤害**在 `onResetWnd @0x1de7fa0` 里从 `data+0x58` **只画一次**
  （`0x1de85e0 ldr x1,[x0,#0x58]` → `FormatNumber @0x114012c` →
  `sprintf("累计伤害:%s")`，字面量 va `0x23fc1f8`），之后没有任何代码重画它。

写 `+0x58` 的只有 `TK_EventManager::sc_nanm_init_state @0x1c6967c`（cmd **0x3073**：
`u64→+0x50`、`u64→+0x58`、`u32→+0x60`、`u32→+0x64`）。真机 hook 出来的顺序是
`sc_nanm_open → init_state → hp_sync →(40ms)→ onResetWnd`，所以**跟 `cs_nanm_open`
回包一起推**就够，不需要登录时提前推（登录推会被 `vertical_slice` 的严格配对
抓成 `0x3073 != 0x27da`）。⇒ 以后遇到“面板某个数字永远是 0”，先分清它是
**实时重画**还是**建造时画一次**：后者必须在对应 `cs_*` 的回包里就带上值。

还没做的两个 0：

- 结算页「我方伤害排名」`妙蛙种子 0（0%）`——**别想着填 `p_fighter+0x48`**。
  试过了，客户端直接 SIGABRT：`+0x48` 是精灵**特效 id**，
  `TK_NodeShow::init @0x1df74f4` 把它交给 `NSGameHelper::setGerEffect @0x1143fa8`，
  填 992 导致 `getGerRealNameWithType` 里 `std::string` 长度炸掉（`e6a1c3c`
  已回退并把这段写进注释）。这行数据来自动作流，要真数字得先编 action 流。
- 面板顶部「全体加攻 +0%」要 `0x3076` buff 帧。

### 5.3 M7 持久化（已开第一刀）

**验收点**（`tools/persistence_check.py`，五阶段 18 条断言，末行
`ALL CHECKS PASSED`）：

1. 打一场 + 领奖：伤害非 0、领奖给 5000、战报有行；
2. 重启：金币不变、累计伤害还在、战报行不变、二次领奖被拒（`0 icons`）、
   **赛季结束时间没变**（旧实现每次启动都重建成 `now+3600`）；
3. 换个角色打最后一下 + 重启：`最后一击` 仍是那个角色（不是退回调用者）；
4. `PKQ_NANM_RESET=1` 重启 = 赛季翻篇：榜单清空、结束时间重建为 `now+3600`、
   金币不动；
5. 打一关（能量 −6、最高关卡 +1）→ 重启：能量/最高关卡/背包逐项不变。
   **这条抓到一个真 bug**：`OnBattleChallenge` 只 `InsertBattle` 不 `SaveRole`，
   全靠 1 Hz 自动存档，重启落在那 1 秒窗口里就会**退能量、丢奖励**；已在
   战斗结束和 `cs_battle_reset_dungeon` 处补上立即存档。

已落库：`role` / `ger` / `item` / `battle_log`（既有，每个改状态的 handler 都
`SaveRole`，另外 tick 每秒自动存档）+ 本轮新增两张表：

- `world_boss(role_id,name,damage,claimed)`：打架 upsert、领奖置 `claimed=1`；
- `world_boss_season(id=1,end_time,last_hitter_role_id)`：单行。`end_time` 让
  重启不再白送一小时，`last_hitter_role_id` 让「最后一击」不退回调用者。
  赛季到期（定时或启动时发现 `end_time` 已过）→ `ResetWorldBoss()` 清空榜单+
  领奖标记、`last_hitter=0`、`end_time=now+3600`；`PKQ_NANM_RESET=1` 强制翻篇。

仍是内存态（重启会退化，但目前可接受）：

- 战斗种子计数 `nanm_fights_`：重启后同一角色第一场的伤害和上次一样；
- **能量恢复只对在线角色跑**（tick 每 6 分钟 +1，只遍历 `roles_`），下线/重启
  期间不回能量。要做“离线恢复”得给 `role` 加 `energy_updated_at` 并在登录时
  按秒差补，属于 M7 的活；
- `bossLevel/maxHp/奖励/时长` 是常量，不是每赛季一行配置；
- **前回战报没有留档**：翻篇后客户端「前回战报」页签是空的（真游戏要留上一赛季
  的榜单，得再开一张历史表）；
- 会话与推送队列（本来就该断）。

下一刀可以拿它当模板：把“背包/最高关卡/能量恢复”也过一遍同一个验收脚本，
看还有没有漏存（目前能量恢复的 tick 只在内存里算，重启会回满/回到 db 值）。

**真机闭环（本轮）**：python 侧打一场（`world_boss` 写入 `(1,vsh11106,992,0)`）→
`pkill` 服务端 → 重启（日志 `[world] restored 1 world-boss entries`）→ 冷启动
客户端 → 前回战报显示 `最后一击 vsh11106 / 总伤害:992（0.10%）`。

### 5.4 下一个里程碑（M8）候选 —— **没有规格，先选方向**

M7 已经收口。下面三条按“可见收益 / 风险”排序，选定后先写规格再动手。

**A. 副本进度与奖励（进行中）**

规格：`M8_DUNGEONS.md`（客户端布局、切片、验收表都在里面）。

切片 1（`b4808c3`）：`cs_battle_progress` 原来是错的布局
（`u8 状态 + 7×u16`），客户端把状态字节当列表长度 → 副本界面一直是乱码。
现在按 `PM_AbsolvedInterface::sc_battle_progress` 的真实三段列表下发
（`PM_ChapterProgress{type,chapterId,dungeonId,dungeonCount}` +
满星 id 列表 + `PM_ChapterRewardState`），`StageProto` 也解析了
`type` / `activeneedpass`。

切片 2（`6990667`）：星级 = 胜场按剩余血量比例（80%/40% 两档），输 0 星；
`stage_clear` 表只存最好成绩；满星章节进 perfect 列表，
`PM_ChapterRewardState.totalScore` = 本章星数。敌人改成 `chapter_<id>` 里
第一个 `<Dungeon>` 的 `dungeon_icon`/`dungeon_level`（第 1 章 = 阿柏蛇 lv1），
否则第 1 章是“同种同级对打”，永远拿不到三星。

切片 3（`e8881eb`）：目录改成**以副本为单位**（`DungeonProto`，967 行全部载入），
`cs_battle_challenge` 先校验 `activeneedlevel` 与 `DungeonUnlocked`
（`need_pass == 0 || DungeonStars(need_pass) > 0`）——副本表的 `activeneedpass`
本来就跨章（30011 需要 30002），一条规则同时接住副本链和章节链；拒绝回
`u8 4`（客户端弹「训练师，您还不能挑战这个关卡！」），能量不足回 `u8 3`。
星级表从 `stage_clear` 换成 `dungeon_clear`（schema v5），perfect 列表与
`cs_battle_info` 的 `bestScore` 都按副本 id；`highest_stage` 只在整章清完时前进。

切片 4（`d2ace77`）：**星级宝箱**。反编译确认客户端是手动领取
（`cs_battle_star_reward` 0x27E9，`{u16 chapterId, u16 box}`，应答 0x27EA =
`u8 status + u16 echo + p_reward_info2`），没有「首通自动发奖」这条路；原计划的
首通奖励因此作废。门槛是 box1 = 副本数、box2 = 2×副本数、box3 = 3×副本数（星数），
`rewardState` 是三位已领位图；奖励表 `chapterpage1`（每章有几个箱子）+
`chapterreward`（内容，`rewardid = 10000 + box*100 + 章号`），20007 金币 / 20008 钻石
走角色字段，其余进背包。

切片 5（`23e6922`）：**章节 boss 宝箱**。`xml/chapter/boss_reward` 每章一行，
dungeon 恒为本章最后一个副本；领取 `cs_battle_obtain_boss_reward`（0x27F1，
`{u8 type, u16 chapterId, u16 dungeonId}`），应答 0x27F2 = `u8 status, u8 flag,
u16 chapterId, u16 dungeonId`（status 和 flag 都要 1）；`hasBossReward` 在
「boss 已通关且未领」时为 1。第 1 章 = 500000 金币 + 8 组道具。已领标志进
`chapter_reward.boss_claimed`（schema v7）。`cs_battle_get_boss_reward_info`
（0x27F3）反编译里没有调用点（预览走本地表），暂时留 stub。

切片 6（`cd96488`）：**每日次数 + 付费重置**。`maxtimes` 是每日上限
（967 个副本里 873 个 30 次、94 个 10 次），挑战进入战斗扣一次（输赢都扣），
用光回 `status 2`；`cs_battle_info` 发 `restTimes`/`resetTimes`；
`cs_battle_reset_dungeon`（0x27EB，应答 0x27EC = `u8 status + u16 回显`）扣
1000 金币清空当日用量。表 `dungeon_attempt`（schema v8，`day` 用本地 YYYYMMDD，
跨天读取即归零）。价格是服务端自定的（反编译没有价格表），真机看到确认框文案后
再对齐。

切片 7（`7823e27`）：**特殊副本**。`chapter_special.xml` 39 行（13 组 × 精英/
宝藏/奇遇）载入 `SpecialDungeonProto`；三条新命令 `cs_battle_elite`（0x27FE →
0x2800，`u16 n × PM_EliteInfo{chapterID, dungeonID, rank, PM_RewardInfo}`）、
`cs_battle_elite_get`（0x2801 → 0x2802）、`cs_battle_elite_refresh`（0x2803 →
0x2804）；挑战仍走 `cs_battle_challenge`，type = `specialType`（1/2/3），只校验
`activeneedpass`，能量/次数/结算/`dungeon_clear` 全复用。刷新语义表里查不到，
服务端做成幂等只回 rank。

切片 8（`11e53cb`）：**页 id 修正**。反编译 `PM_AbsolvedConfigure` 证实它按
`type - 1` 索引 5 个 `chapterpage` 表、`queryChapterPage @0x1185040` 拒绝 1..5 之外，
而章节表的 `type` 列恒为 0——切片 1–7 发的 type=0 客户端一条都匹配不上。现在
`StageProto::page` 按文件赋 1/2/4，所有协议的 type 都发页 id，`OnBattleProgress`
每页一条前沿（`chapterlist2` 的 2001 `activeneedpass=0`），`highest_stage` 只跟页 1。

切片 9（`4e1436f`）：**扫荡**。`cs_battle_dungeon_raids`（0x27E6 → 0x27E7）
请求 `{u16 dungeonId}`，应答 `u8 status + u8 体力 + u16 n + n × p_reward`；
`p_reward` = `{u32 exp, u32 coin, u16 n1 + n1×{u8,u32,u8}, u32 reputation,
u16 n2 + n2×pItemView}`。status 2–7 的文案从客户端字符串读出（体力不足 / 冒险次数
不足 / 该关卡没完成3星通过 / 该关卡未解锁 / vip等级不足 / 等级不足）。服务端要求
3 星通过、扣 1 体力 + 1 次数、发 exp/coin，不写 `dungeon_clear`。

切片 10（`7e8f752`）：**战斗包体**。反编译 `sc_fight_request @0x1d9bcb4` →
`structDatas @0x1d9b334` 证实包体从 `u16 mode` 开始：mode 0 = `u32 count` + 一个
结果字节（写进 `sc_fight+0x19`），mode 1/其它 = 96 字节一个的动作序列。切片 3 起
的 MVP 包体让客户端从 `dungeonId` 低 16 位开始解析，全错位；现在按 mode 0 发，
遥测字段（seed/exp/gold/log）留在结果字节之后，客户端不读。

切片 11（`8ccb10f`）：**结算包体**。反编译 `TK_NetStructFight::sc_battle_challenge
@0x1d9bfa4` 的 switch 只有 1/2/3/4 四个分支，status 0 直接返回 `nullptr`；
`PM_LayerDungeonUnit::sc_battle_challenge @0x149e6d0` 缓存包体后 `toFight
@0x149da64` 再解析一次，拿到 null 就销毁缓存——所以 status 0 客户端什么都不做。
现在发 status 1：`sc_fight_request`（mode 0 空动作流）+ `sc_fight_reward`
（`u16 hasReward, u32 exp, u32 coin, u16 精灵行, u32 reputation, u16 道具行, u32 尾`）
+ `sc_fight_sore`（星级 u8）。顺带修了扫荡 `p_reward` 漏发的尾字段。

M9 切片 1（`8e9859a`）：**买体力**。`cs_role_buy_energy`（0x2779）请求 `u8 count`，
应答 0x277A = `u8 status, u8 flag, u16 energy, u16 buyTimes`；价格表
`xml/role_buyenergy` 46 行（times 0..2 = 50 钻石、3..4 = 100…），每管体力表里没写，
MVP 定 120（允许溢出）。schema v9 加 `role.energy_buy_times`。

M9 切片 2（`6bfba72`）：**商店购买**。`cs_shop_buy`（0x29D0）请求
`{u16 shopId, u16 goodsId, u16 num}`，应答 0x29D1 只有一个 `u8 status`（1 = 成功，
2..18 是文案，0/>18 落通用文案）；`cs_shop_buy_num`（0x29CD，空体，只在
`onEnterGame` 发一次）应答 0x29CE = `u16 n` + n 条
`{u16 shopId, u16 goodsId, u16 bought, u16 丢弃, u8 refreshType}`。限购上限 = `BuyNum`
（-1 无限），表 `shop_purchase`（schema v10）。**`MoneyType` 已钉死**：
`TK_ShopSubItem::onResetWnd` 把 `+0x38` 直接喂 `GetConfigValue("currency.xml")`，
`xml/description/currency` 的 `Type` 就是它，`getCurrency` 的分支字段也对得上，
数据侧每个店的货币全部自洽。服务端目前只建模 1 钻石 / 2 金币，其余发 6
（其它货币不足）。**已知缺口**：买完不发货币同步包——客户端顶栏的金币/钻石要等到
下次 `cs_role_info` 才刷新（`sc_shop_buy` 只回一个 status，自己不改货币）。
~~`TK_RoleData::sc_role_update_coin` 未解~~ **已做**（`feac5e2`）：0x277D =
`{u64 金币, u64 徽章}`、0x277F = `{u32 钻石}`，纯推送（protocol.yaml 里没有）。
商店/邮件/首领/星级宝箱/买体力/重置副本后都会推，买完顶栏立刻变。
`cs_role_info` 改成 62 字段并去掉了多余的状态字节（`sc_role_info`
@0x1e38450 序言直接 ReadUINT32，没有 skip）—— 旧布局 + 状态字节是顶栏
「等级 300 / 钻石乱数」的根因，真机已确认等级/经验条恢复。`feac5e2` 当时写下的
「93 字段」是错的，见下面 62 字段的正解。

**真机已验（2026-11-08 00:39，冷启动后主城）**：顶栏
`金币 6.00千 / 徽章 0 / 钻石 0 / 体力 120/120`，等级 5、经验条 99%。
金币和体力分子都由 62 字段快照提供，体力的分母由**客户端补丁**提供：
`sc_role_base_config`（0x27CB）虽然被 `TK_RoleData::C2 @0x1e37a4c`
`registerResponseObject` 过，但客户端**不 dispatch** 这个包（frida 对照：0x2782
的 `sc_role_update_energy` 命中，0x27CB 的 `sc_role_base_config` 不命中；同一个
cmd 还被 `PM_LayerHonorShop::C2 @0x16279b8` 注册，槽位争用），所以
`TK_RoleData+0x100` 一直是构造时的未初始化堆（三次启动见过 41728 / 52528 /
53104）。既然改客户端是允许的，`patch_client_loading.py --m10` 在
`TK_RoleData::C2` 里把 120 直接写进 `+0x100`，一次解决。

**踩坑**：补丁桩里的返回跳转必须是真 `bl`（0x94xxxxxx）。用 `b_enc()` 发出的 `b`
不会回到桩，构造函数在 `str CCObject vtable` 之前就返回，下一个跑起来的
`PM_GalacticaManager::C2` 会在 `blr x3` 上 SIGSEGV（`pc=0x2bf1200`，零填充区）。
`b_enc` 只适合纯跳转。

**顶栏金币/体力显示 0 的根因已找到并修掉**（`cs_role_info` 的帧本来就只有 62
字段，`feac5e2` 的「93 字段」是错的）。旧版按函数地址线性扫 `Read*` 调用，看到的是
失败路径里的重复读，于是把 7/8/9/10（经验/金币/徽章/钻石）之后的东西整体后移，
金币被放到 66 位（帧外）、体力放到 75 位；等级在第 6 位、漂移之前，所以看着是对的。
正解：沿**成功边**遍历（`cbnz w0,T` 走 T，`cbz w0,T` 走 fall-through），再把每个
store 块的期望函数指针按 `.rela.dyn` 相对重定位 addend 对 `dynsym`，得到 setter 名
与偏移。完整 62 字段表已在 `PROTOCOL_REAL.md`「追加四」；关键槽位：
6 等级 +0x68、7 经验 +0x70、8 金币 +0x78、9 徽章 +0x80、10 钻石 +0x88、
13 VIP +0xbc、15 体力 +0xc4、17 下一点体力绝对时间 +0xdc、52 首发精灵 +0x1d8。
`TK_RoleData+0xac` 是 `setTowerCoin`（塔币），不是关卡进度；`highest_stage`
只在 `sc_account_login` 的 `WriteRoleSummary` 里下发。
另外补了体力推送 0x2782 = `{u16 体力, u32 下一点绝对时间}`（`sc_role_update_energy`
@0x1e32140），战斗/扫荡/买体力后顶栏体力条和倒计时立刻刷新。

**已撤销：试炼窟/世界BOSS 的返回箭头（2026-11-08 记的「点不动」是误判）**

真机结论：三个面板（试炼窟 / 世界BOSS / 商店）右上箭头**都能点**，设备坐标
`(990, 247)`。上一轮说「点不动」是把 x 写成 870 造成的坐标错误，不需要补丁。
下面这段反编译记录仍然有效（谁在管哪个 selector），只是不要再当断点读。

已确认（frida / 反编译）：
- 箭头**有**接线：`PM_LayerProvingMain::onCloseClicked @0x17741fc` →
  `PM_FunctionManager::goFunction(301, this)`；它的
  `onResolveCCBCCMenuItemSelector @0x1774250` 只认三个名字
  `onCloseClicked` / `OnMoneyClick` / `OnPaoHuanClick`（字符串在
  `0x2378950 / 0x23b8ca0 / 0x23b8cb0`），都不匹配就返回 null。
- 世界BOSS 面板：`TK_NodeNanMan::onCloseClick @0x1de5464`，resolver
  `onResolveCCBCCMenuItemSelector @0x1de3a8c`（另有
  `onResolveCCBCCControlSelector @0x1de55a8`）。
- 真机点箭头位置会激活一个 **listener=null** 的 `CCMenuItemImage`
  （frida 打印 `item=CCMenuItemImage target=None`）——也就是 CCB 里的 selector
  名字没被 resolver 认出来，`m_pListener` 留空，点了什么也不做。

**已做**：hook 两个 resolver（`0x1774250` / `0x1de3a8c`，selector 名在 **x2**
不是 x1）打印真实名字与返回值，结论变了：

- 试炼窟 `PM_LayerProvingMain`：CCB 只送 `onDetailClicked`（→ **NULL**，这是给
  卡片模板用的）和 `onCloseClicked`（→ 正常解析）。箭头的处理器是好的。
- 世界BOSS `TK_NodeNanMan`：9 个名字全部解析成功
  （`downinfoClose` / `onRuleClicked` / `onReportClicked` / `onAchivmentClick` /
  `onAutoBattleClick` / `onBattleClick` / `onRelifeClick` / `OnGetRewardClick` /
  `onAddBuffClick`），**根本没有 close/back 选择器** —— 也就是说这个面板的顶部
  箭头不是 `TK_NodeNanMan` 的选择器节点。
- 真机在「世界BOSS」面板的标题条上竖着扫（x=870，y=200/240/280/320/360）
  **一个 CCMenuItem 都没被激活**，而同一点在试炼窟里曾经激活过下面的
  `PM_NodeEntranceIndexUnit`（列表行）——那是 x 打错了；x=990、y=247 就能点到
  箭头。

**坐标换算（踩过的坑）**：客户端设计分辨率 640×1223 被**非等比**拉伸到
1080×2340，所以 `device_x = logical_x × 1.6875`、`device_y = (1223 − ui_y) × 1.9131`
（**不是**等比 + 黑边）。验证过的点：返回箭头 `(990, 247)`、试炼 `(760, 2150)`、
商店买按钮、世界BOSS 挑战 `(532, 1872)` / 结算确定 `(537, 1546)`。
`tools/frida_ui_text.py` 会把全场景的 label 文本连同算好的 `tap=(x,y)` 一起打出来，
找不到某个按钮时先跑它，别再猜坐标。

**另一个坑**：面板层（`PM_LayerProvingMain`、`TK_NodeNanMan` …）**不在**
`CCDirector::getRunningScene()` 的子树里，`frida_dump_scene.py` 走树看不到它们；
要抓实例就 hook 它的 `C2`（`PM_LayerProvingMain::C2 @0x17749e4`、
`TK_NodeNanMan::C2 @0x1de5c44`）。

下一刀候选（按收益/风险）：
1. ~~邮件~~ **切片 1–2 已做**（`30e381a` 收件箱/领取、`32cf920` 批量领取/删除；
   0x2C9C 红点 / 0x2C89 列表 / 0x2C8E 领取 / 0x2CB6 批量 / 0x2C90 删除，
   `sMailCell` 与 `p_reward` 布局见 `M10_MAIL.md`，真机验过）。
1b. ~~顶栏金币/体力~~ **已做并真机验过**（本轮）：62 字段真实布局 + 体力推送
   0x2782 + 客户端补丁 `--m10`（体力上限 120）；断言在 `vertical_slice`
   3b/13f/13g、`persistence_check` 阶段 7。真机顶栏 `120/120`。
2. **其余货币**：徽章/积分/公会货币/奥义/荣誉/竞技场奖章/砸蛋积分/飞行石/修行/
   精灵印记/联盟金币 —— 槽位现已按真实偏移接上（9 徽章 +0x80、12 积分 +0x90、
   43 公会货币 +0x94、45 奥义 +0x98、46 荣誉 +0x9c、47 竞技场积分 +0xa0、
   53 券 +0x19c、54 飞行石 +0x1a0、58 修行积分 +0xa4、62 砸蛋积分 +0xb4），
   但 `Role` 里一个都没有字段、也没有产出渠道，加之前先定产出（任务/活动/副本）。
3. **充值**：`xml/shop/pay` 8 个档位；单机服可全部拒绝或做假发货。
4. **动作流**（`structDatas` mode 非 0 的 96 字节动作对象）——真机标记为高风险。
5. ~~真机验证商店/结算页~~ **结算页已验**（2026-11-07 23:36）：试炼窟 → 世界BOSS →
   `挑战`（`cs_nanm_fight` 0x308F，应答 208B）→ 胜利结算窗正常渲染
   （`累计伤害 992/1.00百万`、金币/徽章奖励位、`确定`、右下 `x2`），说明
   M8 切片 10/11 的 `structDatas` mode 0 包体不会被客户端判成 `nullptr`。
   顺带确认登录时的 `push cmd=0x2782` 确实发出（`/tmp/pkq_srv.log`）。
   商店（`cs_shop_buy` 0x29D0）仍未真机验：`试炼窟` 面板的返回箭头点了没反应。


`sc_battle_elite_update`（0x2806）反编译里**没有注册点**，确认不实现。

**B. 战斗表现（逐回合 action 流）**

现状：`cs_battle_challenge` 下发的 `structDatas` 是 `actionCount=0` 的“一帧秒杀”，
客户端不播动作（结算页右上角「第1回合」是静态文本）。服务端已经有
`BattleResult::log`（回合 × 攻击记录），把它编成客户端 action 流就能播。
风险最高：客户端 action logic 在 fix 版里是空 stub，格式要靠反编译
`TK_NetStructFight` 的解析函数；收益也最高（这是与真游戏最大的观感差距）。

**C. 当前战报 / Boss 状态**

`当前战报` 页签目前恒显示「（Boss重生中）」+「战斗还未开始」，因为
`sc_nanm_reborn`(0x309A) / `sc_nanm_stop`(0x3089) 这两个包我们从不发。
照着 `TK_EventManager::sc_nanm_reborn` 的字段填一帧即可，工作量最小，
但纯粹是补一个页签。

推荐 **A**：它把“100 章内容”真正接上（现在等于只有 1 条可打），
而且判据是协议级、可断言，不依赖真机观感。


---

## 6. 文档地图（别再全文读）

- **`HANDOFF_PROMPT.md`** —— 开新会话时整段复制给下一个人/下一个会话的开机词
  （读什么 / 基线命令 / 当前任务顺序 / 硬环境 / 五条最贵的坑）。

| 文件 | 体量 | 用法 |
|---|---|---|
| `HANDOFF_M6.md` §1–§4 | 12 KB | 协议线格式（`sc_nanm_open`/`cs_nanm_fight`/`structDatas`） |
| `HANDOFF_M6.md` §5 | 20 KB | 每个崩溃的根因（5.1 动作流 / 5.2 面板 / 5.3 队伍阵型） |
| `HANDOFF_M6.md` §6 | 6 KB | **40 条「不要重复的判断」** —— 动手前扫一眼 |
| `HANDOFF_M6.md` §7 | 8 KB | 关键地址表（结算/战斗/世界BOSS/队伍/物品） |
| `HANDOFF_M6.md` §8–§10 | 4 KB | 工具表 + 基线自检 + 开工提示词 |
| `M8_DUNGEONS.md` | 3 KB | M8 规格：副本/章节链、`sc_battle_progress` 真实布局、验收表 |
| `M9_ECONOMY.md` | 9 KB | M9 规格：`MoneyType` 证据表、买体力/商店切片、验收表 |
| `M10_MAIL.md` | 13 KB | M10 规格：`sMailCell` 逐字段布局、`p_reward` 布局、tid 0 渲染路径、批量领取/删除、真机验收、缺口 |
| `M15_DSIGN.md` | 24 KB | M15 规格：签到/补签/7 天箱/月奖/喂养、`p_rewardValue` 真实 layout |
| `M16_TASK.md` | 34 KB | M16 规格：六类下发/领取、宝箱 70001–70020、日常计数器（§2.7）、世界首领时段（§2.8）、0x4E8C 推送（§2.9） |
| `M17_POKEDEX.md` | 15 KB | M17 规格：图鉴两条 info 的帧、**六个宝箱与 `xml/pokedex_reward` 的映射**、`state` 0/1/2、领取 0x2D5B/推送 0x2D57、真机探针、缺口（入口/宝典） |
| `M20_GERBOOK.md` | 14 KB | M20 规格：宝典八 tab 与 `label_id` 的对应、0x5AA1/0x5AA7/0x5AAA 三条帧、**83 条收集任务的进度规则与奖励模型**、原 UI 闭环的真机步骤、余下七条命令 |
| `M7_PERSISTENCE.md` | 6 KB | M7 规格：迁移/存档时机/验收矩阵（已完成） |
| `ARM64_CHECKLIST.md` | 6 KB | 必须 arm64 真机确认的 A/B/C 清单（16 项待验 + 未实现后必验 + 总回归） |
| `PROTOCOL_REAL.md` | 19 KB | `sc_*` 字段序列（反编译证据） |
| `protocol.yaml` | 262 KB | 1,354 条命令契约，**用 grep 查，不要读** |
| `NEXT_STEP.md` | 390 KB | 实验日志（110 节，新条目追加末尾），**只 grep** |
| `README.md` | 3 KB | **已过期**：还写着「卡在 loading index 14」，M5/M6 之后不成立 |

---

## 7. 检索（比通读快 100 倍）

```bash
grep -n "^## 2026-11" NEXT_STEP.md         # 按日期列条目（最近的追加在末尾）
grep -n "0x4E8C" NEXT_STEP.md M16_TASK.md  # 按协议号定位
```

---

## 8. 并发写者 / 环境状态（重要）

**本轮（2026-12-22 B7 收尾，代码+tests+文档+截图+环境恢复）**：
本轮代码已提交 `5a234da feat(m33)`（M33 家园任务状态机、72专场 `PlanRandom72`、合成
协议修复；4 files +808/-284）与 `44b6ac1 docs(b7)`（up_stage 不可达记录）；文档同步
`M33_HOME_TASK_CIRRUS.md` / `M30_COMBINE.md` / `M32_FEEDBACK.md` / `M7_PERSISTENCE.md` /
`ARM64_CHECKLIST.md` / `HANDOFF_NEXT.md` / `PLAN_B.md`（session 68）/ `NEXT_STEP.md`。
基线：build / `--self-test` / ctest 1/1、`vertical_slice` **418 ×2**、
`persistence_check` **266**、stub_report **259/997**、schema **v52**。arm64 原 UI：
M33 家园任务大厅/悬赏/状态机/魔藤/兑换通过，`cs_home_up_stage 0x5145` 不可达；
103 全部子面板通过；110 联系GM 原 UI 不可达（证据 `m32_feedback_*_20261222.jpg`、
`m33_up_stage_main_city_20261222.jpg`、`m30_compose_*` 均存 `artifacts/b7_20261221/`，
不提交）。环境已恢复：仅保留一个服务进程原 12381 `build/pkq-server --port 12381
--http-ports 80,11010,12380 --advertise-ip 127.0.0.1 --db /tmp/pkq_b7.db`（pid 19389，
日志 `/tmp/pkq_b7_restore.log` `[db] schema at version 52 (was 52)`）；12387/12388 测试
进程已杀；`adb reverse --list` 有 80/11010/12380/12381，emulator-5554 在线。新模块
继续按“协议断言 + 持久化 + 一次 arm64 原 UI 验收”走，B8 剩余 997 条桩只登记不批量实施。

**上一轮（2026-12-21 M44 王者Boss折扣券信息，服务端 + 测试 + 文档 + 截图）**：
改动：`include/pkq/world.hpp` 新增 `kCmdTitlebossDiscountTicketInfo=0x4895`/
`kScTitlebossDiscountTicketInfo=0x4896` 与 `OnTitlebossDiscountTicketInfo` 声明；
`src/world.cpp` 新增只读 handler（读 `u32 selector`，写 `u32 0 + u16 0 + u16 0`，日志
`titleboss discount ticket info role=<id> selector=<n> rows=0/0`）；`frame.hpp`/`protocol.yaml`/
`--self-test`/schema v52 均无改动。`tools/vertical_slice.py` 新增
`read_discount_ticket_row`/`titleboss_discount_ticket_info` 与 1 条 M44 断言（总 **412 ×2**，
同库重启双账号 `m44aa1`/`m44bb2` 全绿）；`tools/persistence_check.py` 新增 phase 74 一条
（总 **262**，SIGKILL 前后 8 字节空帧与角色快照一致，`SCHEMA_VERSION=52` 不变）；
`stub_report --no-log` **258 implemented / 998 stubs**。arm64 原 UI：`/tmp/pkq_m44_ui.db`
副本 + `m5_launch.sh` 冷启动 `M5 PASS (error get=0)`；主城顶部充值入口 `PM_ChargeEntry
(965,466)` 打开原充值面板，实收 `0x4895 in=4B→0x4896 out=8B`（两次），8 张充值卡均显示
「可用代金券：0」，无 SIGSEGV，截图 `artifacts/m44_titleboss_discount_tickets_20261221.png`；
验收后恢复原 12381 服务（`/tmp/pkq_b7.db`，v52）。文档 `M44_TITLEBOSS_DISCOUNT_TICKET_INFO.md` /
`HANDOFF_NEXT.md` / `M7_PERSISTENCE.md` / `ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。
下一步：按 `stub_report` 继续低成本切片；折扣券 active/cancel/read 与 B8 剩余 998 条协议桩只登记不批量实施。

**上一轮（2026-12-21 M43 好友搜索，服务端 + 测试 + 文档 + 截图）**：
改动：`include/pkq/world.hpp` 新增 `kCmdFriendExplore=0x2DC8`/`kScFriendExplore=0x2DC9`、
`OnFriendExplore`/`WriteExploreFriendRow` 声明并更新好友切片注释；`src/world.cpp` 新增只读
handler（`ReadString` → `LoadArenaRivals` 排除自己并按名字子串过滤 → `u16 n + parseExploreFriend`
10 字段行，`canAdd=0`，日志 `friend explore role=<id> query=<text> rows=<n>`）；
`frame.hpp`/`protocol.yaml`/`--self-test`/schema v52 均无改动。`tools/vertical_slice.py` 新增
`read_explore_friend_row`/`friend_explore` 与 1 条 M43 断言（总 **411 ×2**，同库重启双账号
`m43cc3`/`m43dd4` 全绿）；`tools/persistence_check.py` 新增 phase 73 一条（总 **261**，SIGKILL
前后命中/未命中帧与搜索账号角色快照一致，`SCHEMA_VERSION=52` 不变）；`stub_report --no-log`
**257 implemented / 999 stubs**。arm64 原 UI：`/tmp/pkq_m43_ui.db` 副本 + `m5_launch.sh` 冷启动
`M5 PASS (error get=0)`；`PM_LayerFriend::create(0)` 添加好友页搜索 `vsi2742` 实收
`0x2dc8 in=9B→0x2dc9 out=46B`、`[world] friend explore role=1 query=vsi2742 rows=1`，原列表显示
`vsi2742 / 在线 / 等级:3 / 战斗力:1.99千`，截图 `artifacts/m43_friend_explore_20261221.png`；
验收后恢复原 12381 服务（`/tmp/pkq_b7.db`，v52）。文档 `M43_FRIEND_EXPLORE.md` /
`HANDOFF_NEXT.md` / `M7_PERSISTENCE.md` / `ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。
下一步：按 `stub_report` 继续低成本切片；好友 add/delete 与 B8 剩余 999 条协议桩只登记不批量实施。

**上一轮（2026-12-21 M42 好友添加列表，服务端 + 测试 + 文档 + 截图）**：
改动：`include/pkq/world.hpp` 新增 `kCmdFriendGetAddList=0x2DBA`/`kScFriendGetAddList=0x2DBB` 与
`OnFriendGetAddList` 声明；`src/world.cpp` 新增只读 handler（空请求 → `u16 0` 空 `parseExploreFriend`
列表，日志 `friend add list role=<id> rows=0`）；`frame.hpp`/`protocol.yaml`/`--self-test`/schema v52
均无改动。`tools/vertical_slice.py` 新增 `friend_add_list` 解析 helper 与 1 条 M42 断言（总 **410 ×2**，
同库重启双账号 `m42fa1`/`m42fc3` 全绿）；`tools/persistence_check.py` 新增 phase 72 一条（总 **260**，
SIGKILL 前后帧与角色快照一致，`SCHEMA_VERSION=52` 不变）；`stub_report --no-log` **256 implemented /
1000 stubs**。arm64 原 UI：`/tmp/pkq_m42_ui.db` 副本 + `m5_launch.sh` 冷启动 `M5 PASS (error get=0)`；
`PM_LayerFriend::create(0)` 显示四个原标签页，点「添加好友」`(336,461)` 实收
`0x2dba in=0B→0x2dbb out=2B`、`[world] friend add list role=1 rows=0`，空列表截图
`artifacts/m42_friend_add_list_20261221.png`；验收后恢复原 12381 服务（`/tmp/pkq_b7.db`，v52）。
文档 `M42_FRIEND_ADD_LIST.md` / `HANDOFF_NEXT.md` / `M7_PERSISTENCE.md` / `ARM64_CHECKLIST.md` /
`PLAN_B.md` / `NEXT_STEP.md`。下一步：按 `stub_report` 继续低成本切片；好友 add/delete/explore 与
B8 剩余 1000 条协议桩只登记不批量实施。

**上一轮（2026-12-21 M41 ItemManager 装备升/降装，服务端 + 测试 + 文档 + 截图）**：
改动：`include/pkq/domain.hpp` 新增 `EquipRecord`/`kTrainerEquipGerId=1000`/`Role::equips`/`equips_dirty`；
`src/domain.cpp` `ConsumeItem` 归零同步删装备；`include/pkq/repository.hpp` / `src/repository.cpp`
schema **v51→v52** 新表 `item_equip(role_id,item_id,ger_id,pos)` PK + `UNIQUE(role_id,ger_id,pos)`、
v51 迁移补种 `3503@33`、`LoadEquips`/`SaveEquips` 并入 `SaveRole`；`include/pkq/world.hpp` /
`src/world.cpp` 新增 4 个命令常量、5 个状态码、`kMaxSpiritEquipPos=65`、`WriteEquipList`/`PushEquips`
（`PushBagRefresh` 在 0x296D 后补推）、`OnItemUpEquip`/`OnItemDownEquip`、`OnGerPosList` 按装备枚举；
`tools/vertical_slice.py` 新增 1 条 M41（总 **409 ×2**，同库重启双账号 `m41fa1`/`m41fb2` 全绿）；
`tools/persistence_check.py` phase 71 五条（3 条 SIGKILL + v50→v52 迁移改造 + 新增 v51→v52 迁移；总数 255 净 +4 到 **259**，`SCHEMA_VERSION=52`）；
`stub_report --no-log` **255 implemented / 1001 stubs**。**bug 修复**：原 `OnItemDownEquip` 回包第二字段误发
item_id，客户端 `sc_item_down_equip @0x1da9fc8` 按 gerID 匹配导致客户端槽位不更新；改为回显 gerID 并同步
断言。arm64 原 UI：升装 `0x2973 in=25B→out=18B`（10316 山羊角@ger1 pos4）；阵型宝石面板点「卸下」
实收 `0x2971 in=9B→out=10B`，修复后 UI 槽位清空、有效星级 1→0；测试副本预置 Type106 `14101 火魂石LV.1`
（旧 3503 为 Type65，原 UI 阵型宝石列表只筛 Type106）；截图 `artifacts/m41_formation_equip_20261221.png`、
`artifacts/m41_gem_down_before_20261221.png`、`artifacts/m41_gem_down_after_20261221.png`；验收后恢复 12381
原服务（`/tmp/pkq_b7.db` 完成 v51→v52 迁移）；设备库/`build/libgame_fix28.so` 未提交。文档
`M41_ITEM_EQUIP.md` / `HANDOFF_NEXT.md` / `M7_PERSISTENCE.md` / `ARM64_CHECKLIST.md` / `PLAN_B.md` /
`NEXT_STEP.md`。下一步：按 `stub_report` 继续低成本切片；B8 剩余 1001 条协议桩只登记、不批量实施。

**早前（2026-12-21 M40 StoneWar 基础信息帧，服务端 + 测试 + 文档）**：
改动：`include/pkq/world.hpp` 新增 `kCmdStoneInfo`/`kScStoneInfo` 与 `OnStoneInfo` 声明；
`src/world.cpp` 新增 19 字节零状态 `OnStoneInfo` handler（只读、不写库、无 schema/迁移/
`frame.hpp`/`protocol.yaml` 改动）。`tools/vertical_slice.py` 新增 1 条 M40（总 **408 ×2**，
同库重启双账号全绿）；`tools/persistence_check.py` 新增 phase 70 一条（总 **255**，SIGKILL 前后
帧与角色快照一致，`SCHEMA_VERSION=51` 不变）；`stub_report --no-log` **253 implemented /
1003 stubs**。arm64 原 UI 冷启动加载阶段实收 `0x2A95→0x2A96 out=19B` 并进入主城；试炼页滚动到
符文争夺时客户端 `PM_NodeEntranceIndexUnit::checkWarning` 列表单元格 SIGSEGV（非本轮协议解析失败），
未取得主面板截图；已恢复设备 12381 原服务与 `/tmp/pkq_b7.db`；设备库/`build/libgame_fix28.so`
未提交。文档 `M40_STONEWAR_INFO.md` / `HANDOFF_NEXT.md` / `M7_PERSISTENCE.md` / `ARM64_CHECKLIST.md` /
`PLAN_B.md` / `NEXT_STEP.md`。下一步：按 `stub_report` 选下一片剩余高调用者；StoneWar 其余写帧与
B8 剩余 1003 条协议桩只登记、不批量实施。

**早前（2026-12-21 M39 公会申请/搜索/日志/邀请，服务端 + 测试 + 文档）**：
改动：`include/pkq/world.hpp` 新增六对命令常量与六个 `OnFamily*` 声明；`src/world.cpp` 新增六个
handler（取消/拒绝/同意申请、空日志、原始名字搜索、邀请），`agree_join` 复用 `JoinGuild` 持久化
`guild_member`；无 schema/迁移/`frame.hpp`/`protocol.yaml` 改动。`tools/vertical_slice.py` 新增 4 条
M39（总 **407 ×2**，同库重启双账号全绿）；`tools/persistence_check.py` 新增 phase 69 两条（总 **254**，
SIGKILL 前后搜索/成员与 SQLite 行一致，`SCHEMA_VERSION=51` 不变）；`stub_report --no-log` **252 implemented /
1004 stubs**。arm64 原 UI 已用 `build/libgame_fix28.so` + `/tmp/pkq_b7.db` 副本验收公会 `动态` 日志面板
（截图 `artifacts/m39_guild_log_20261221.png`），随后恢复设备 12381 原服务与 `/tmp/pkq_b7.db`；
设备库/`build/libgame_fix28.so` 未提交。文档 `M39_GUILD_APPLY_SEARCH_LOG.md` / `HANDOFF_NEXT.md` /
`M7_PERSISTENCE.md` / `ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。下一步：按 `stub_report`
选下一片剩余高调用者；公会其余写/读命令与 B8 剩余 1004 条协议桩只登记、不批量实施。

**早前（2026-12-21 M38 公会管理写命令，服务端 + 测试 + 文档）**：
改动：`include/pkq/world.hpp` 新增五对命令常量、`kGuildTitleVice`/`kGuildTitleMemberRequest`/
`kGuildTextMaxBytes` 与五个 `OnFamily*` 声明；`src/world.cpp` 新增五个写 handler（踢人、公告、口号、
职位/转让、弹劾会长），全部复用 `guild`/`guild_member` 并做失败回滚，无 schema/迁移/`frame.hpp`/
`protocol.yaml` 改动。`tools/vertical_slice.py` 新增 5 条 M38（总 **403 ×2**，同库重启双账号全绿）；
`tools/persistence_check.py` 新增 phase 68 两条（总 **252**，SIGKILL 前后回包与 SQLite 行一致，
`SCHEMA_VERSION=51` 不变）；`stub_report --no-log` **246 implemented / 1010 stubs**。arm64 原 UI
已用 `build/libgame_fix28.so` + `/tmp/pkq_b7.db` 副本验收公告/口号编辑（截图
`artifacts/m38_guild_notice_20261221.png`），随后恢复设备 12381 原服务与 `/tmp/pkq_b7.db`；
设备库/`build/libgame_fix28.so` 未提交。文档 `M38_GUILD_MANAGEMENT.md` / `HANDOFF_NEXT.md` /
`M7_PERSISTENCE.md` / `ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。下一步：按 `stub_report`
选下一片剩余高调用者；公会其余写/读命令与 B8 剩余 1010 条协议桩只登记、不批量实施。

**上一轮（2026-12-21 M37 公会成员权限与弹劾列表，服务端 + 测试 + 文档）**：
改动：`include/pkq/world.hpp` 新增三对命令常量与 `OnFamilyRequestList` / `OnFamilyGetMemberPower` /
`OnFamilyImpeachList` 声明；`src/world.cpp` 新增三个只读 handler（权限位图会长 1..7、副会 2/4、
弹劾列表非会长 roleID、申请列表固定 0/0）；无 schema/迁移/`frame.hpp`/`protocol.yaml` 改动。
`tools/vertical_slice.py` 新增 3 条 M37（总 **399 ×2**，同库重启双账号全绿）；
`tools/persistence_check.py` 新增 phase 67 一条（总 **250**，SIGKILL 前后三项回包一致，`SCHEMA_VERSION=51` 不变）；
`stub_report --no-log` **241 implemented / 1015 stubs**。arm64 原 UI 已用 `build/libgame_fix28.so` +
`/tmp/pkq_b7.db` 副本验收成员面板（截图 `artifacts/m37_guild_members_20261221.png`），随后恢复设备 12381
原服务与 `/tmp/pkq_b7.db`；设备库/`build/libgame_fix28.so` 未提交。文档 `M37_GUILD_MEMBER_POWER.md` /
`M7_PERSISTENCE.md` / `ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。下一步：按 `stub_report`
选下一片剩余高调用者；公会写操作与 B8 剩余 1015 条协议桩只登记、不批量实施。

**早前（2026-12-20 114 成就，服务端 + 测试 + 文档）**：
改动：`include/pkq/domain.hpp` `SessionState::achievement_claimable`；`include/pkq/world.hpp`
新增 `kTaskTypeAchievement`、成就条件常量（409/2001/2002/2005/2201/2202/2203/2207/2208/
2224/2225）、`PushAchievementChange` 与 `NanmRankOfRole` 声明；`src/world.cpp`
`EvaluateTask` 新增战力/竞技场历史最高名次/同时出战/世界首领午晚排名判定与未建模条件
诚实 0，`NanmRankOfRole` 按累计伤害排名（0 伤害返回 0），`PushAchievementChange` 用连接级
集合去重后发 type-3 `0x4E8C`，`OnTaskGetInfo` 重建集合、`OnTaskOperate` 清集合，并在
战斗/扫荡/道具/精灵成长/竞技场/招财/世界首领路径接入；`tools/vertical_slice.py` 新增 3 条
114（总 **393 ×2**，fresh role `account+"ach114"`）；`tools/persistence_check.py` phase 31
加分午间排名成就推送断言、新增 phase 64 三条（总 **245**，`SCHEMA_VERSION=51` 不变，
无迁移 fixture 改动）；文档 `M34_ACHIEVEMENT.md` / `M16_TASK.md` / `M7_PERSISTENCE.md` /
`ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。设备库/设备服 12381、
`build/libgame_fix28.so` 未触碰。下一步：arm64 原 UI 验收（114 成就）与 B7 遗留面板；
B8 剩余 187 条协议桩覆盖只登记、不实施。

**上一轮（2026-12-20 家园收尾 M33，服务端 + 测试 + 文档）**：
改动：`include/pkq/catalog.hpp` / `src/catalog.cpp` 解析 `xml/home/home_state`
（2 状态 build/item gate）与 `xml/home/homecirrus`（8 行、六候选精灵、chance+must
扁平奖励）；`include/pkq/domain.hpp` 新增 `Role::homeland_point / HomeTask /
HomeCirrusState` 与 dirty 标志；`include/pkq/world.hpp` / `src/world.cpp` 新增 7 命令
常量、`kScRoleUpdateHomeland=0x279F` 与状态码，实现 `OnHomeUpStage / OnHomeTaskInfo /
OnHomeTaskOperate / OnHomeBountyTaskInfo / OnHomeCirrusInfo / OnHomeCirrusFight /
OnHomeCirrusOperate / OnHomeExchange`、任务种子/推进/行编码、魔藤行编码与奖励、
`WriteRoleSnapshot` 字段 51 真实家园点、魔藤 op2 扣钻石；`include/pkq/repository.hpp` /
`src/repository.cpp` `kSchemaVersion=51`，v50→v51 加 `homeland_point` 列 +
`home_task`/`home_cirrus` 表，`Load/SaveHomeTasks`/`Load/SaveHomeCirrus` 并入
`SaveRole`；`tools/vertical_slice.py` 新增 9 条 M33（总 **390 ×2**，fresh role
`account+"hm33"`，推送缓冲表加 `0x279F`/`0x5142`）；`tools/persistence_check.py`
`SCHEMA_VERSION=51`、phase 63 三条（总 **241**，含 v50→v51 迁移 fixture），
v36/v37/v38 fixture 同步 DROP 新表/列；文档 `M33_HOME_TASK_CIRRUS.md` /
`M7_PERSISTENCE.md` / `ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。
设备库/设备服 12381、`build/libgame_fix28.so` 未触碰。下一步：**114 成就**；
B8 剩余 187 条协议桩覆盖只登记、不实施。

**上一轮（2026-12-20 110 联系GM，服务端 + 测试 + 文档）**：
改动：`include/pkq/world.hpp` / `src/world.cpp` 新增 `kCmdRoleSuggestOpen 0x2794 /
kScRoleSuggestOpen 0x2795 / kCmdRoleSuggest 0x2796 / kScRoleSuggest 0x2797`、
`OnRoleSuggestOpen`（固定 `u8 1`）与 `OnRoleSuggest`（两段 `ReadString` 校验、600 秒
冷却查 `LastFeedbackAt`、写入 `SaveFeedback`）；`include/pkq/repository.hpp` /
`src/repository.cpp` `kSchemaVersion=50`、v49→v50 建 `feedback` 表 + 索引、
`SaveFeedback / LastFeedbackAt`；`src/main.cpp --self-test` 2 条映射断言；
`tools/vertical_slice.py` 新增 3 条 110（总 **381 ×2**，fresh role `account+"gm110"`）；
`tools/persistence_check.py` `SCHEMA_VERSION=50`、phase 62 三条（总 **238**），
v36/v37/v38 fixture DROP `feedback`；文档 `M32_FEEDBACK.md` / `M7_PERSISTENCE.md` /
`ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。设备服 12381 未触碰（pid 88274，
db md5 `b8987fbb482fe3db16c6db3c5a2f4202`，schema v44）；`build/libgame_fix28.so` md5
未变 `91bfbc53519fe128f5caaf21659719cc`。下一步：**804/716/713 home 剩余 7**。

**上一轮（2026-12-20 404 膜拜钻石兽，服务端 + 测试 + 文档）**：
改动：`include/pkq/domain.hpp` `Role` 新增 `worship_task_id / worship_seq /
worship_task_fought / worship_fight_reward`，`Guild` 新增 `worship_day / worship_times /
worship_reward`；`include/pkq/world.hpp` / `src/world.cpp` 新增 4 条命令常量与
`OnFamilyWorshipInfo / OnFamilyWorshipLimit / OnFamilyWorship /
OnFamilyWorshipFight`、`PickWorTask`、`EvaluateTask` 条件 125/800/801/802/803、
`PushWorTaskChange / PushGuildWorship`、`OnTaskOperate` type-6 领取与 64001 合成钻石
奖励；`include/pkq/frame.hpp` `ResponseCommandFor` 4 条；`src/repository.cpp`
`kSchemaVersion=49` + v48→v49 条件加 7 列、`SaveRole/LoadRoleBy*` 与 `SaveGuild/LoadGuilds`
读写；`src/main.cpp --self-test` 4 条映射断言；`tools/vertical_slice.py` 新增 10 条
（总 **378 ×2**，fresh role `account+"w404"` 完整走完 17 个任务与奖池）；`tools/persistence_check.py`
`SCHEMA_VERSION=49`、phase 61 三条（总 **235**），v36/v37/v38 迁移 fixture 均 DROP 7 列；
`protocol.yaml` 补 `cs_family_worship 0x343a` / `cs_family_worship_fight 0x343c`；文档
`M31_WORSHIP.md` / `M7_PERSISTENCE.md` / `ARM64_CHECKLIST.md` / `PLAN_B.md` /
`NEXT_STEP.md`。设备服 12381 未触碰（pid 88274，db md5
`b8987fbb482fe3db16c6db3c5a2f4202`，schema v44）；`build/libgame_fix28.so` md5 未变
`91bfbc53519fe128f5caaf21659719cc`。下一步：**110 联系GM**（`0x2796/0x2794`）。

**上一轮（2026-12-20 103 合成炉，服务端 + 测试 + 文档）**：
改动：`include/pkq/catalog.hpp` / `src/catalog.cpp` 加载 combine（115）/RandomCombine
（39 成本格）/megaGer（20 行）/mirror（3 段）/alphager_compose（8）/zequip_trainer_compose
（96）/supergeneral 与 commonconfig 合成键，并修正随机类别物品池为客户端
ItemManager 同口径；`include/pkq/world.hpp` / `src/world.cpp` 新增 9 命令及 3393/3394
推送、`PendingMirror`、`OnCombineDo`（kind 1..9）/`OnCombineInfo`/`OnCombineMegaInfo`/
`OnCombineDoMega`/`OnCombineDecomposeBirds`/`OnCombineEvolution`/`OnGerMirrorInfo/Convert/
Commit`；`src/repository.cpp` `SaveGers` UPDATE 同步可变 `type_id`（schema 仍 v48）；
`src/main.cpp --self-test` 9 条映射断言；`tools/vertical_slice.py` 新增 18 条（总
**368 ×2**）；`tools/persistence_check.py` phase 60 三条（总 **232**）；文档
`M30_COMBINE.md` / `M7_PERSISTENCE.md` / `ARM64_CHECKLIST.md` / `PLAN_B.md` /
`NEXT_STEP.md`。设备服 12381 未触碰（pid 88274，db md5
`b8987fbb482fe3db16c6db3c5a2f4202`，schema v44）；`build/libgame_fix28.so` md5 未变
`91bfbc53519fe128f5caaf21659719cc`。随后由下一轮完成 **404 膜拜钻石兽**（本轮已实现）。

**上一轮（2026-12-20 115 分解炉，服务端 + 测试 + 文档）**：
改动：`include/pkq/catalog.hpp` / `src/catalog.cpp` 新增 `EquipDecomposeExp` /
`DecomposeGrade` / `FindDecomposeBook` 并解析 `xml/item/equip_decompose`、
`equip_dec_grade`、`decompose_book`；`include/pkq/world.hpp` / `src/world.cpp`
新增五命令常量、`PendingDecompose`、`OnItemDecompose/ByMoney/Again/ByMoneyCost/AgainCost`
与奖励规划/校验/替换/编码 helper；`src/main.cpp --self-test` 5 条映射断言；
`tools/vertical_slice.py` 7 条断言（总 **350 ×2**）；`tools/persistence_check.py`
phase 59 四条（总 **229**，`SCHEMA_VERSION=48` 不变）；文档 `M29_DECOMPOSE.md` /
`M7_PERSISTENCE.md` / `ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。
schema 仍 v48；设备服 12381 未触碰（pid 88274，db md5
`b8987fbb482fe3db16c6db3c5a2f4202`，role1 终端态不变）；`build/libgame_fix28.so`
md5 未变 `91bfbc53519fe128f5caaf21659719cc`。下一步：**103 合成炉**（8 条）。

**上一轮（2026-12-20 B4 尾 3 技能冷却/战场命令/Type-105 拆行，服务端 + 测试 + 文档 + 截图）**：
改动：`include/pkq/domain.hpp` `KarosState::plane_skill_cd`；`include/pkq/world.hpp`
删 `KarosPlaneState::skill_use_time`、加 `kScItemBag`/`kPlaneCopyUidBase`/`IsPlaneSplitItem`
守卫与 Karos 尾 7 命令常量/声明；`src/world.cpp` 实现 `KarosSkillRows` 读/清理冷却、
`PlaneCopyUid`/`ResolvePlaneItemUid`/`WriteItemBag` 按份拆行、`PushBagRefresh`、
`PushItems`/`PushItemCounts` 降级、`OnKarosRoleDtl/Replay/Talk/GetTalk/GetRank/Reborn/
SeasonInfo`、`KarosSeasonEndUnix`；`src/repository.cpp` schema **v43**（`plane_skill_cd`
表，v42→v43 迁移 + Load/Save）；`include/pkq/frame.hpp` + `src/main.cpp --self-test` 7 条
映射；`tools/vertical_slice.py` B4 tail 3 + `split_rows`/`comp0_refresh`；
`tools/persistence_check.py` `SCHEMA_VERSION=43` + phase 51d + v38→v43 迁移；文档
`ARM64_CHECKLIST.md` / `M24_GUILD_PLANE.md` §16 / `M7_PERSISTENCE.md` / `PLAN_B.md` /
`HANDOFF_NEXT.md` / `NEXT_STEP.md` / `tools/coords.json`；截图 `artifacts/b4tail3_*`。
schema **v43**（`data/pkq.db` 已从 `/tmp/pkq_b4tail3_before.db` 恢复并迁移；终态 role1
`level=1/exp=0/role_rank=1/gold=48236974/diamond=12780/energy=180`、`karos.plane_level=2/
special_display_type=0`、`plane_equip`/`plane_skill_cd` 0 行、Type-105 仅 23101/23102/23106
各 1）；12381 运行当前 build（pid 21707，日志 `/tmp/pkq_srv.log`）；基线复跑 build /
`--self-test` / ctest 1/1 / `vertical_slice` **311 ×2** / `persistence_check` **210** 全绿；
`build/libgame_fix28.so` 未动（md5 `91bfbc53519fe128f5caaf21659719cc`）。
真机日志关键行：`[world] plane compose role=1 mode=1 item=23202 groups=1 cost=500000
status=0`、`pre-push cmd=0x2984 out=1754B`、`karos talk role=1 len=7 rows=1`、
`cmd=0x39f6 in=9B -> out=24B`、`karos get rank role=1 rows=1`、`cmd=0x39f9 in=0B ->
out=29B`、`karos role dtl role=1 target=1 server=1`、`cmd=0x39ed in=8B -> out=8B`、
`karos use plane skill role=1 pos=1 args=0/0 status=0 useTime=1797698010`。

**上一轮（2026-12-19 B4 尾 2 飞机装配/改装，服务端 + 测试 + 文档 + 截图）**：
改动：`include/pkq/catalog.hpp` / `src/catalog.cpp` 新增 `AirportNatureProto` /
`PlaneEquipSignProto` / `PlaneEquipCombineProto`、`ItemProto::sub_star` 与三表解析
（55/50/24 行）；`include/pkq/domain.hpp` 新增 `KarosState::plane_equip`；
`include/pkq/world.hpp` / `src/world.cpp` 实现 `OnPlaneEquipInfo` / `OnPlaneEquip` /
`OnPlaneDownEquip` / `OnPlaneEquipComposeBatch` 四 handler、`WritePlaneEquipInfo`、
`0x5b05/0x5b07/0x5b0b/0x5b0d` 常量与 plane_equip_sign 槽位守卫；
`include/pkq/frame.hpp` + `src/main.cpp --self-test` 加 4 条映射断言；
`src/repository.cpp` schema **v42**（v41→v42 建 `plane_equip` 表 + Load/Save）；
`protocol.yaml` 修正 `cs_plane_equip` 请求第 4 个 `u16`；`tools/vertical_slice.py`
B4 tail 2 断言、`tools/persistence_check.py` `SCHEMA_VERSION=42` + phase 51c +
v38→v42 迁移；文档 `ARM64_CHECKLIST.md` / `M24_GUILD_PLANE.md` §15 / `M7_PERSISTENCE.md` /
`PLAN_B.md` / `HANDOFF_NEXT.md` / `NEXT_STEP.md` / `tools/coords.json`；截图
`artifacts/b4tail2_*_20261219.png`。
schema **v42**（`data/pkq.db` 已从 `/tmp/pkq_planetest_before.db` 恢复后迁移，终态
role1 `level=1/exp=0/role_rank=1/gold=48236974/diamond=12780/energy=180/coin_buy_times=2`、
`karos.plane_level=2/special_display_type=0`、`plane_equip` 0 行、无临时 Type105 道具）；
12381 运行当前 build（pid 97871，日志 `/tmp/pkq_srv.log`）；基线复跑 build / `--self-test` /
ctest 1/1 / `vertical_slice` **310 ×2** / `persistence_check` **209** 全绿；
`build/libgame_fix28.so` 未动（md5 `91bfbc53519fe128f5caaf21659719cc`）。
真机日志关键行：`[world] plane equip role=1 plane=6 slot=1 item=23201 old_plane=0
status=0 changed=1`、`0x5b05 in=14B -> out=13B`、`pre-push cmd=0x5b0c out=2202B`、
`0x5b07 in=4B -> out=13B`、`[world] plane compose role=1 mode=0 item=23202 groups=1
cost=500000 status=0`、`0x5b0d in=9B -> out=1B`。

**上一轮（2026-12-19 B4 尾选飞机/解锁与特殊飞机状态，服务端 + 测试 + 文档 + 截图）**：
改动：`include/pkq/domain.hpp` `KarosState` 加 `plane_valid` / `special_display_type`；
`include/pkq/world.hpp` 加 5 条命令常量与 `OnKarosPlaneSelect` / `OnKarosPlaneChange` /
`PushKarosPlaneState`；`include/pkq/frame.hpp` 显式映射 `0x3A06→0x3A07` / `0x3A31→0x3A32`；
`src/repository.cpp` schema **v41**（`karos.special_display_type` + `karos_plane` 表，
v40→v41 幂等迁移 + `LoadKaros`/`SaveKaros`）；`src/world.cpp` 实现三 handler、dispatch、
`OnKarosInfo` 末尾刷新；`src/main.cpp --self-test` 加两条映射断言；
`tools/vertical_slice.py` B4 尾断言、`tools/persistence_check.py` phase 51b +
`SCHEMA_VERSION=41`；`protocol.yaml` `response_fields` 修正；文档
`ARM64_CHECKLIST.md` / `M24_GUILD_PLANE.md` / `M7_PERSISTENCE.md` / `PLAN_B.md` /
`HANDOFF_NEXT.md` / `NEXT_STEP.md`；截图 `artifacts/b4tail_*_20261219.png`。
schema **v41**（`data/pkq.db` 已从 v40 备份恢复后迁移）。基线复跑 build / `--self-test` /
ctest 1/1 / `vertical_slice` **309 ×2**（两个 fresh DB）/ `persistence_check` **208**
全绿；`build/libgame_fix28.so` 未动（md5 `91bfbc53519fe128f5caaf21659719cc`）。
真机前备份 `data/pkq.db` → `/tmp/pkq_b4tail_before.db`；临时 seed role1 level=40、
karos.plane_level=6 与钥匙 20085/20093/21040/20054 各 1，验收后停服清 `-wal/-shm` 恢复
备份并重启（schema 迁移到 41），终态 role1 rank=1 / level=1 / exp=0 / gold=48236974 /
diamond=12780 / energy=180 / coin_buy_times=2、`karos.plane_level=2` /
`special_display_type=0`、`karos_plane` 空；12381 运行当前 build（日志 `/tmp/pkq_srv.log`）。
真机日志关键行：`0x3a06 in=1B -> out=1B`、`karos plane select role=1 plane=11 status=0
special=11`、`0x3a31 in=8B -> out=1B`、`karos plane change role=1 uid=20093 item=20093
plane=11 status=1 valid=1798292237`、`uid=20085 item=20085 plane=11 status=1 valid=-1`、
`push cmd=0x3a33 out=8B`。

**上一轮（2026-12-19 C1 批 6 收尾全量回归，文档/坐标/部署脚本 + 真机录屏）**：
改动：`tools/deploy.sh` 新增（构建+self-test+ctest+重启+就绪等待，`--cold-start` 可选）；
`tools/coords.json` 新增 main_city 入口与 egg/chapter/dungeon/battle/世界BOSS/培育室/背包/
任务/签到/邮件等实测坐标；`ARM64_CHECKLIST.md` / `PLAN_B.md` / `HANDOFF_NEXT.md` /
`NEXT_STEP.md` 更新；截图/录屏 `artifacts/c1_*_20261219.png`、
`artifacts/c1_walkthrough_20261219.mp4`。无服务端/客户端代码改动；schema 仍 v40；
基线 build / `--self-test` / ctest 1/1 / `vertical_slice` **308 ×2**（两个 fresh DB）/
`persistence_check` **207** 全绿。真机前备份 `data/pkq.db` → `/tmp/pkq_c1_before.db`；
回归中真实战斗 30058 写库并在服务重启后保持（`level=3 exp=27 energy=179`、used=1），
收尾已恢复备份并清 WAL；终态 role 1 rank=1 / level=1 / exp=0 / gold=48236974 /
diamond=12780 / energy=180 / coin_buy_times=2；12381 运行当前 build（pid 1535，日志
`/tmp/pkq_srv.log`），
最终冷启动 `M5 PASS (error get=0)`，无 SIGSEGV；`build/libgame_fix28.so` 未动（md5
`91bfbc53519fe128f5caaf21659719cc`）。录屏 180s 覆盖服务重启+冷启动登录→各入口。

**上一轮（2026-12-19 B6 概率公示面板，服务端 + 测试 + 文档 + 截图）**：
改动：`include/pkq/frame.hpp` `ResponseCommandFor` 补 `0x5B69→0x5B6B`、`0x5B6C→0x5B6F`；
`include/pkq/world.hpp` 新增 `kCmdRateInfo=0x5B69` / `kCmdRateClass=0x5B6C` /
`kCmdRateSearch=0x5B70` 与三个 `OnRate*` 声明；`src/world.cpp` 在 `HandleCommand` 加
三条分支，匿名命名空间新增 `RateRow/RateGroup/RateClass/RateTier`、`RateItemPool`、
`RateSpiritPool`、`AddUniformRateRows`、`AddGachaStarGroup`、`BuildRateClasses`、
`RateGroupTitle/RateRowTitle`、`LowerAscii`、`WriteRateGroup`，并实现三个只读 handler
（4 类：扭蛋概率/装备礼盒/精灵蛋/其他礼盒；万分比 0.01% 单位；搜索回显 ids+keyword
后按关键词/id 过滤）；`src/main.cpp --self-test` 加三条映射断言；
`tools/vertical_slice.py` 新增 `CMD_RATE_*`、`rate_info/rate_class/rate_search` 与 B6
4 条断言（总 **308**）；`tools/coords.json` 补 `main_city.quick_page_toggle/rate_entrance`、
`rate_panel`、`flow_b6_rate`；文档 `ARM64_CHECKLIST.md` / `HANDOFF_NEXT.md` /
`NEXT_STEP.md` / `PLAN_B.md` / `M27_GACHA.md`；截图
`artifacts/b6_entrance_20261219.png`、`b6_rate_panel_20261219.png`、
`b6_rate_equip_20261219.png`、`b6_rate_other_20261219.png`、
`b6_rate_search_20261219.png`。schema 仍 **v40**，无 repository/persistence 改动；
`persistence_check` 仍 **207** 全绿；`vertical_slice` **308 ×2**（两个 fresh DB）全绿；
build / `--self-test` / ctest 1/1 全绿。真机验收前备份 `data/pkq.db` →
`/tmp/pkq_b6_before.db`，未改设备库；12381 运行当前 build（pid 81951，日志
`/tmp/pkq_srv.log`），冷启动 `M5 PASS (error get=0)`，无 SIGSEGV；
`build/libgame_fix28.so` 未动（md5 `91bfbc53519fe128f5caaf21659719cc`）。
真机日志关键行：`[world] rate info classes=4`、
`[net] session 1 cmd=0x5b69 in=0B -> out=59B`、
`[world] rate class id=1 groups=6 rows=21`、
`[net] session 1 cmd=0x5b6c in=1B -> out=789B`、
`[world] rate class id=2 groups=7 rows=132`、
`[world] rate class id=4 groups=16 rows=461`、
`[world] rate search ids=6 keyword="1" groups=4 rows=21`、
`[net] session 1 cmd=0x5b70 in=29B -> out=404B`。

**上一轮（2026-12-19 B5 转生真实规则，服务端 + 测试 + 文档 + 截图）**：
改动：`include/pkq/catalog.hpp` 新增 `kRoleBaseMaxLevel=300` /
`kRoleRankLevelBonus=300` / `kRoleLevelTableMax=600` / `RoleLevelCapForRank()`；
`include/pkq/domain.hpp` / `src/domain.cpp` 新增 `Role::LevelCap()`，`Role::AddExp`
按 `LevelCap()` 封顶（`AddGerExp` 仍 `kMaxLevel=50`）；`include/pkq/world.hpp`
新增 `kScRoleUpdateLevel=0x277B` / `kScRoleUpdateExp=0x277C`、
`kRoleRankNeedLevel=kRoleBaseMaxLevel`；`src/world.cpp` `OnRoleDoTransmigration`
成功写 `level=1 exp=0`、先 `SaveRole`、pre-push `0x277C`/`0x277B`，`cs_version`
按登录态动态写 `maxLevel`（登录前 300、rank1 600）；`src/main.cpp --self-test`
增加 7 条角色上限/升级封顶断言；`tools/vertical_slice.py` 推送缓冲表加
`0x277B/0x277C`、`cs_version` 300 断言、`need_level=300`、拒绝后 level/exp/rank 与
登录后 cs_version 断言（**304 ×2**）；`tools/persistence_check.py` 阶段 34 更新为
level300/exp123、加 pre-push 载荷与 cs_version600 断言、阶段 52（真实扫荡经验验证
rank0 300 封顶、rank1 599→600、600 表顶、SIGKILL 保持）+ 总 **207**；schema 仍
**v40**（无 repository 改动）。`tools/coords.json` 补 `main_city.team/proving`、
`formation_main`、`trainer_equip_panel`、`trainer_rank_panel`、`proving_panel`、
`dojang_panel`、`flow_b5_transmigration`、`flow_b5_dojang`。文档 `ARM64_CHECKLIST.md` /
`HANDOFF_NEXT.md` / `NEXT_STEP.md` / `PLAN_B.md` / `M19_TRANSMIGRATION.md`；截图
`artifacts/b5_role_panel_before_20261219.png`、
`b5_trainer_rank_before_20261219.png`、`b5_after_transmigration_20261219.png`、
`b5_role_info_after_20261219.png`、`b5_growth_panel_after_20261219.png`、
`b5_dojang_ch11_20261219.png`、`b5_role_panel_after_restart_20261219.png`。
基线复跑 build / `--self-test` / ctest 1/1 / `vertical_slice` **304 ×2** /
`persistence_check` **207** 全 `ALL CHECKS PASSED`。
`data/pkq.db` 真机验收前备份 `/tmp/pkq_b5_before.db`；验收把 role 1 播种为
`level=300 exp=123 role_rank=0` 后通过原面板转生，终态 `level=1 exp=0 role_rank=1
gold=48236974 diamond=12780 energy=180 coin_buy_times=2`、schema 40，
`dojang_clear` 1–10（11 章因 rank1 显示挑战）。12381 运行当前 build（pid 71328，
日志 `/tmp/pkq_srv.log`，重启后为冷启动后的新日志），客户端冷启动
`M5 PASS (error get=0)`，主城顶栏 `等级 1 / 0%`，无 SIGSEGV；
`build/libgame_fix28.so` 未动（md5 `91bfbc53519fe128f5caaf21659719cc`）。
验收时观察到的关键日志：`[world] role do_transmigration role=1 rank 0 -> 1
level 300 -> 1 cap=600`、`[net] session 1 cmd=0x27b5 in=0B -> out=4B`、
`pre-push cmd=0x277c out=8B`、`pre-push cmd=0x277b out=2B`（重启前旧日志已被
`m5_launch.sh` 覆盖）。

**上一轮（2026-12-19 B4 飞机技能/升级，服务端 + 测试 + 文档 + 截图）**：
改动：`include/pkq/catalog.hpp` / `src/catalog.cpp` 新增 `AirplaneSkillProto` /
`MegaAircraftCostProto` / `MegaAircraftProto` 与 `airplane_skills()` / `FindAirplaneSkill()` /
`mega_aircraft()` / `FindMegaAircraft()`，解析 `xml/airplane_skill/airplane_skill`（60 行）
与 `xml/item/megaaircraft`（55 模板，拆 `<aircraft>...</aircraft>` 后读 `<updateneed>`）；
`include/pkq/domain.hpp` `Role::KarosState` 增 `plane_level`（模板 id，默认 1）；
`src/repository.cpp` schema **v40**（v39→v40 `ALTER TABLE karos ADD COLUMN plane_level
INTEGER NOT NULL DEFAULT 1`，`LoadKaros` 归一化 ≤0→1，`SaveKaros` `?10`）；
`include/pkq/world.hpp` 新增 `kCmdKarosPlaneUplevel 0x39D3` / `kSc 0x39D4`、
`kCmdKarosUsePlaneSkill 0x3A08` / `kSc 0x3A09`、升级/技能状态码与 Type105 id 范围、
`KarosPlaneState::skill_use_time[5]`、`OnKarosPlaneUplevel`/`OnKarosUsePlaneSkill` 声明；
`src/world.cpp` 新增 `KarosAircraftSpeed`、`KarosSkillRow`/`KarosSkillRows`、
`WriteCarlosPlayerPart` 写真实 `craft->id` 与 `speed*10`、`OnKarosInfo` 写 `plane_level`、
`OnKarosSelf` 写实际技能 count + 9B 行、`OnKarosPlaneUplevel`、`OnKarosUsePlaneSkill`、
dispatch 两个 case + `OnKarosMove` 用飞机 speed；`tools/vertical_slice.py` B4 三组断言
（总 **303** 条）；`tools/persistence_check.py` phase 51 + `SCHEMA_VERSION=40`（总 **202** 条）；
`tools/coords.json` 实测升级/技能按钮坐标；文档 `ARM64_CHECKLIST.md` / `HANDOFF_NEXT.md` /
`NEXT_STEP.md` / `PLAN_B.md` / `M7_PERSISTENCE.md` / `M24_GUILD_PLANE.md`；截图
`artifacts/b4_plane_upgrade_before_20261219.png`、`b4_plane_upgraded_20261219.png`、
`b4_skill_used_20261219.png`。schema **v40**（`data/pkq.db` 已迁移）。基线复跑 build /
`--self-test` / ctest 1/1 / `vertical_slice` **303 ×2** / `persistence_check` **202** 全
`ALL CHECKS PASSED`。`data/pkq.db` 备份 `/tmp/pkq_b4_before.db`；真机验收后 role 1
`gold=48236974 / diamond=12780`、`karos.plane_level=2`，为验收手动塞入 `item` 23101/23102/23106
各 1（背包技能道具保留）；12381 运行当前 build（pid 53887，日志 `/tmp/pkq_srv.log`），
客户端冷启动 `M5 PASS (error get=0)`；`build/libgame_fix28.so` 未动（md5
`91bfbc53519fe128f5caaf21659719cc`）。日志关键行：`[catalog] 60 飞机 skills, 55 飞机模板`、
`karos plane uplevel role=1 status=0 plane=2 next=2 gold=48236974 diamond=12780` +
`cmd=0x39d3 in=0B -> out=1B`、`karos use plane skill role=1 pos=2 args=0/0 status=0
useTime=...` + `cmd=0x3a08 in=9B -> out=6B`；无 SIGSEGV。

**上一轮（2026-12-19 B3 其余高命中桩，服务端 + 测试 + 文档 + 截图）**：
改动：`include/pkq/domain.hpp` `Role` 增 `common_flags`/`maintask_flags`（unordered_map<u64,u8>
+ dirty）、`include/pkq/repository.hpp` / `src/repository.cpp` schema **v39** `role_flag` 表 +
v38→v39 `CREATE TABLE IF NOT EXISTS` + `LoadRoleFlags`/`SaveRoleFlags` 并入 `SaveRole` 事务；
`include/pkq/catalog.hpp` / `src/catalog.cpp` 解析 `xml/role_head_frame` 1..117；
`include/pkq/frame.hpp` `0x38a8 → 0x38ad`；`include/pkq/world.hpp` 六组命令常量 + 8 个 `On*`
声明；`src/world.cpp` 8 个 handler（gather、pkqBook 查询/设置、maintask 查询/设置、race2
knockout、trumpet、trainerRear）+ dispatch；`tools/vertical_slice.py` B3 断言（300 条）、
`tools/persistence_check.py` phase 50 + `SCHEMA_VERSION=39`（200 条）；`tools/coords.json`
实测坐标（main_city.brood/role_info、role_info_panel、change_head_panel）；文档
`ARM64_CHECKLIST.md` / `HANDOFF_NEXT.md` / `NEXT_STEP.md` / `PLAN_B.md` /
`M7_PERSISTENCE.md`；截图 `artifacts/b3_brood_20261219.png`、
`b3_change_head_20261219.png`、`b3_head_frames_20261219.png`。schema **v39**（`data/pkq.db`
已迁移）。基线复跑 build / `--self-test` / ctest 1/1 / `vertical_slice` **300 ×2** /
`persistence_check` **200** 全 `ALL CHECKS PASSED`。`data/pkq.db` 备份
`/tmp/pkq_b3_before.db`；真机验收只读请求未改角色数值，role 1 仍
`gold=53236974 / diamond=13780 / energy=180 / coin_buy_times=2`、`role_daily(20261219)`
key 2=2/14=2/15=1/16=1，`role_flag` 0 行；12381 当前运行新 build（pid 2652，`--port 12381
--http-ports 80,11010,12380 --advertise-ip 127.0.0.1 --db data/pkq.db`，日志
`/tmp/pkq_srv.log`）；客户端冷启动 `M5 PASS (error get=0)`，当前停在主城；
`build/libgame_fix28.so` 未动（md5 `91bfbc53519fe128f5caaf21659719cc`）。日志关键行：
`cmd=0x2d51 in=1B -> out={291,139,139,3,471}B`、`0x608e in=8B -> out=9B` ×5、
`0x348b in=4B -> out=2622B` ×4、`0x38a8 in=1B -> out=3B` ×2、`0x4015 in=8B -> out=9B` ×2、
`0x41a3 in=1B -> out=26B` ×2；无 SIGSEGV。不可达入口证据：PM_NodePkqBookEntrance 在
PM_LayerHome 为 hidden（getOpenState 关闭态且 PM_LayerPkqBookMain 要 0x6082 回包）、
PM_LayerKingRaceInterface::createEntryDialog 返回 0（赛场菜单无 KingRace 项）、
TK_LayerHornBtn 不在运行场景树且 TK_LayerHornMain::create 只由 HornBtn/道具使用调用。

**上一轮（2026-12-19 B2 活动中心/日常，服务端 + 测试 + 文档 + 截图）**：
改动：`include/pkq/catalog.hpp` / `src/catalog.cpp`（解析 `xml/activatys` 为
`ActivityItemProto{type, need_level, name, activate_ccbi}` + `FindActivityItem`）、
`include/pkq/frame.hpp`（0x279A→0x279C）、`include/pkq/domain.hpp` 无新字段但 schema
升 **v38**：`src/repository.cpp` `role.coin_buy_times`（v37→v38 `ALTER TABLE`，两个
role SELECT 尾列、SaveRole `?18`）、`include/pkq/world.hpp` 12 条命令常量 + 招财/
体力/tvcard/任务常量 + `On*` 声明、`src/world.cpp` 12 个 handler + `LocalDayStart` +
`EvaluateTask` 2012/130 + 快照字段 31 + 去掉 `ShouldAnswer` 的 0x2E7D 静默；
`tools/vertical_slice.py` B2 步骤（299 条断言）、`tools/persistence_check.py` phase 49
两条（SIGKILL 保持 + v37→v38 迁移）+ `SCHEMA_VERSION=38`；`tools/coords.json` 实测
坐标；文档 `ARM64_CHECKLIST.md` / `HANDOFF_NEXT.md` / `NEXT_STEP.md` / `PLAN_B.md` /
`M16_TASK.md` / `ECONOMY.md` / `M7_PERSISTENCE.md`；截图 `artifacts/b2_*_20261219.png`。
schema **v38**（`data/pkq.db` 真机已迁移）。基线复跑 build / `--self-test` / ctest 1/1 /
`vertical_slice` **299 ×2** / `persistence_check` **197** 全 `ALL CHECKS PASSED`。
`data/pkq.db` 因真机验收被改动（备份 `/tmp/pkq_b2_before.db`）：role 1
`coin_buy_times 0→2`、`gold 53176974→53236974`、`diamond 13782→13780`、
`energy 120→180`；`role_daily(20261219)` key 2=2（消耗钻）、14=2（招财）、15=1、16=1
（领体力槽 1）。12381 当前运行新 build（pid 4664，`--port 12381 --http-ports
80,11010,12380 --advertise-ip 127.0.0.1 --db data/pkq.db`，日志
`/tmp/pkq_b2_device.log`）；客户端冷启动 `M5 PASS (error get=0)` 两次，当前停在
`TK_LayerEventRecoveryEnergy`；`build/libgame_fix28.so` 未动（md5
`91bfbc53519fe128f5caaf21659719cc`）。日志关键行：`activity get_list rows=10` +
`cmd=0x2e7d in=0B -> out=397B`、`tvcard info ids=506 ... cmd=0x3afd out=136B`、
`coin multi buy role=1 count=1 cost=1 times=1/2 ... cmd=0x279a in=3B -> out=14B`、
`role get energy role=1 slot=1 energy=180 mask=1 ... cmd=0x278e in=1B -> out=1B`。

**上一轮（2026-12-18 B1 扭蛋切片 2，服务端 + 测试 + 文档 + 截图）**：
改动：`include/pkq/world.hpp`（三条命令常量、`kBoxItemType=24` / `kBoxCoin1000Id=21510`
/ `kBoxCoin1000Amount=1000` / `kBoxItemOpenMax=100` / `kBoxItemOk=1` / `kBoxItemRefused=2`、
`OnBoxItem/OnBoxItemMulti/OpenBoxItems/OnBoxShopBoxDtl` 声明）、`src/world.cpp`
（`HandleCommand` 三条分支 + 礼盒奖励/合并/命中池 helper + `ApplyBoxRewards` 按 count
生成精灵 + `OpenBoxItems` / handler）、`tools/vertical_slice.py`（第 32 节 +6 条）、
`tools/persistence_check.py`（phase 48 两块）、新增只读探针 `tools/frida_shopdtl_state.py`、
`M27_GACHA.md` / `ARM64_CHECKLIST.md` / `HANDOFF_NEXT.md` / `NEXT_STEP.md` / `PLAN_B.md`
与截图 `artifacts/b1_*.png`。schema **仍 v37**（无新表）。基线复跑 build / `--self-test`
/ ctest 1/1 / `vertical_slice` **293 ×2** / `persistence_check` **194** 全 `ALL CHECKS PASSED`。
`data/pkq.db` 因真机开箱被改动：role 1 `gold(金币) 53175474 -> 53176974`、`diamond 13782`
不变、`item 84` 2→1、`81` 2→0、`63` 仍为 2；验收前备份 `/tmp/pkq_b1_before.db`。
12381 已用当前 build 重启运行（pid 14531，日志 `/tmp/pkq_srv.log`）；客户端已冷启动
`M5 PASS (error get=0)`，当前停在原版扭蛋面板；`build/libgame_fix28.so` 未动
（md5 `91bfbc53519fe128f5caaf21659719cc`）。日志关键行：登录 `cmd=0x2ef4 in=0B -> out=36B`；
礼盒页 `box open ... box=84 count=1 left=1 rows=1 ... coin=53175974` + `cmd=0x2ee1 in=2B ->
 out=10B`、`box open ... box=81 count=2 left=0 rows=1 ... coin=53176974` + `cmd=0x2eed in=6B
-> out=10B`，每次 pre-push `0x277d/0x277f/0x27c3`；探针输出
`rows=[[1797609600,1797609600,1797609600] × 3]`。

**上一轮（2026-12-18 A16 转生入口/UI，仅文档 + 截图，无代码/schema 改动）**：
`data/pkq.db` 本轮被真机测试写成 `role id=1 level=50 role_rank=1`
（测试前备份 `/tmp/pkq_a16_before.db`，当时 `role_rank=0`；`dungeon_clear` 27 条、
`dojang_clear` 1..10 条不变），schema 仍 v37。12381 已重启为当前 build 并运行中；
客户端已冷启动（`M5 PASS (error get=0)`）停在 `PM_LayerDojangMain` 上滑到 11 章
位置。服务端日志 `/tmp/pkq_srv.log`：首轮 `0x27b7 in=0B -> out=28B` ×2、
`role do_transmigration role=1 rank 0 -> 1`、`0x27b5 in=0B -> out=4B`、
`0x27d9 -> out=124B`；重启后 `0x27f5 -> out=46B` 且无 0x27b7。
`frida` 读 `TK_RoleData+0x1a4=1`；`build/libgame_fix28.so` 未动。基线复跑 build/
`--self-test`/ctest 1/1 / vs **287 ×2** / pc **192**。证据截图
`artifacts/a16_trainer_equip.png`、`a16_trainer_rank_panel.png`、
`a16_dojang_ch11.png`、`a16_dojang_ch11_after_restart.png`；全程无 SIGSEGV。

**上一轮（2026-12-18 A15 龙穴面板入口/渲染，服务端 + 测试 + 文档）**：
改动仅在 `include/pkq/world.hpp`（`kDragonNormalIslandSlots=5` /
`kDragonBigBossTargId=6` / `kDragonActiveIslandRows=6`，删 `kDragonTargIdBase`）、
`include/pkq/repository.hpp`（注释）、`src/world.cpp`（`DragonTargIdForNature` /
`DragonNatureForTargId` 改 1..6、0x3a11/0x3a23 pre-push 各 6 行、0x3a0d 槽 1..5、日志
`islands=6`）、`tools/vertical_slice.py`、`tools/persistence_check.py`、
`tools/modules/dragon.json`（hit5/active5/detail5）、文档与截图。**schema 仍 v37，
`data/pkq.db` 未被 A15 真机改写**（`dragon` role1 day=20261218 plane_level=1 其余 0，
`dragon_island` 空）；`build/libgame_fix28.so` md5 仍 `91bfbc53519fe128f5caaf21659719cc`
（本轮无客户端补丁）。12381 已是当前 build 并运行中，客户端冷启动后停在真实入口打开的
`PM_LayerDragonMain` 面板；临时 12382/12387 均已停。基线：build / `--self-test` /
ctest 1/1 / `vertical_slice` **287 ×2** / `persistence_check` **192** 全绿。
证据截图 `artifacts/a15_dragon_plane_entry.png`、`a15_dragon_panel.png`、
`a15_dragon_panel_reopen.png`、`a15_dragon_rank.png`、`a15_dragon_rules.png`，
server 日志 `/tmp/pkq_srv.log`（0x3a23→68B + pre-push 0x3a12→193B，无 SIGSEGV）。

**上一轮（2026-12-18 A10–A14 成熟归一化修复，服务端 + 测试 + 文档）**：
`include/pkq/world.hpp`（`kScHomesteadUpdateMachine=0x4EF9`、`SettleHomesteadRipe`）
+ `src/world.cpp`（`HomesteadMachineForWire` 四处归一化、`SettleHomesteadRipe` 到期清
`end_sec=0` + `SaveRole` + timed push 0x4ef9、TickLoop 调用）+ `tools/persistence_check.py`
phase 41a（2 条）、`tools/vertical_slice.py` 推送缓冲表加 0x4ef9。全量基线：
build / `--self-test` / `ctest 1/1` / `vertical_slice` **286 ×2** /
`persistence_check` **192** 全绿（临时 12384/12387 已清理，数据在 `/tmp`）。
**真机与 `data/pkq.db` 保留本轮验收态**：模拟器在线、12381 仍是**改动前 build**
（旧包不含 0x4ef9 推送，但 0x4ef9 是客户端原有 handler）；`data/pkq.db` 已迁到
schema v37 并被真机验收改写（role1 diamond=13782、homeland.unlocked=2、
monster_uid=126、plot1 已种 30005 end=1797587380 harvest=10137、item 30005=4、
homeland_build(1,2)=1；role2 朋友家园已预置 unlocked=1 + plot1 已种）；
验收前备份 `/tmp/pkq_before_a10.db`（v36）。下一步：先 `pkill -f "pkq-server --port
12381"` 用当前 build 拉起，再 `bash tools/m5_launch.sh` 冷启动客户端补收获/E12–A14。
`build/libgame_fix28.so` md5 仍为 `91bfbc53519fe128f5caaf21659719cc`。

**上一轮（2026-12-18 A7 主城「冒险」原入口真机验收，代码改动
`tools/patch_client_loading.py` + `tools/m5_launch.sh` + `tools/frida_open_chapter.py` +
文档）**：重新生成 `build/libgame_fix28.so`（md5 `f127602273adbec7dfbd5a871069a338`，
不再 patch `allowShow`）并已推到设备；12381 服务端当前 build 运行中；客户端冷启动
`M5 PASS (error get=0)` 后停在主城，底栏「冒险」`(540,2119)` 可点。`data/pkq.db`
未改动：role 1 `vsh11106` `highest_stage=6` / energy 120 / gold 3124789 /
diamond 8982 / badge 1920，`dungeon_clear` 27 行全 3 星、
`chapter_reward(1,1001,claimed=1,boss_claimed=1)`；schema **v35**。AVD 当前以无头
模式运行（`qemu-system-aarch64-headless -avd pkq -gpu swiftshader_indirect -no-window ...`，
日志 `/tmp/emu.log`）；重启前若卡住需清 `~/.android/avd/pkq.avd/*.lock`。

**上一轮（2026-12-18 A5 下一章解锁/切页真机验收）**：
服务端已用当前 build 重启；客户端冷启动后已在主城。验收用临时数据已恢复：
`data/pkq.db` 与验收前备份 `/tmp/pkq_a5_backup.db` 一致
（sha256 `0588fb19...afa0`），role 1 `vsh11106` `highest_stage=6` / energy 120 /
gold 3124789 / diamond 8982 / badge 1920，`dungeon_clear` 27 行全 3 星、
`chapter_reward(1,1001,claimed=1,boss_claimed=1)`；schema **v35**。

**上一轮（2026-12-17 A6 真战斗动作流真机验收，代码提交 `45ee9a9`）**：
12381 服务端已用当前 build 重启（数据见下）；客户端停在章节副本 30001 的
胜利结算页（`妙蛙种子 288 (100.0%)` / 3星 / 经验12 / 金币12）。`data/pkq.db`
因 A6 真机验收又打了两场 30001：role 1 energy 120→119（regen）、gold
3124765→3124789（+24）、diamond 8982 / badge 1920 不变；`dungeon_attempt`
30001 `used=3→5`、`reset_times=0`；`battle_log` role 1 最新 seed
4294967298 / 4294967299。schema **v35**。临时 12386 探针服务端已停。

**更早（2026-12-17 A4 章节 Boss 宝箱真机闭环，代码提交 `9fdbbe9`）**：
`include/pkq/world.hpp`、`src/world.cpp`、`tools/vertical_slice.py`、
`tools/persistence_check.py`、`ARM64_CHECKLIST.md`、`M8_DUNGEONS.md`、
`HANDOFF_NEXT.md`、`NEXT_STEP.md` + `artifacts/boss_box_*_20261217.png` 已入 `main`，
工作区干净。本地 arm64 AVD `pkq` 在线、frida-server 在线；服务端 12381 已用当前
build 重启（含 `9fdbbe9`）；客户端已回到主城（顶栏 `3.12百万 / 8982 / 1920 /
120/120`）。临时 12384 / vs、12387 / persist 验证服务端已停。`data/pkq.db` 因真机
验收改动但未重置：role 1 `vsh11106` level 50 / energy 120 / gold 3124765 /
diamond 8982 / badge 1920 / `ger` 52 条 / item 20002=3、15618/15714/16623/16716
各 1、10313–10318 各 1、20072=10060、20073=60 / `chapter_reward(1,1001,claimed=1,
boss_claimed=1)` / `dungeon_attempt` 30001 day 20261217 used=3 reset=0 /
`role_daily` day 20261217 key 2=9200、8=5、9=1、11=1、13=1；验收用测试邮件已领取
删净。schema **v35**。

**工作区干净**：M16 任务切片 1–5（`9a166d1` / `dcba87e` / `b53ab93` / `eda89c7` /
`e5b440c`）、图鉴侦察（`8650930` / `5866bdf`）、图鉴切片 2（`b9a8906`）都已入 `main`，
本轮（M20 宝典切片 1）收尾后 `git status` 空。没有别的会话在改这些文件。

### 四个会误判的坑

- `m5_launch.sh` 只在服务端进程不存在（或处于 `PKQ_LOADING_SILENT`）时才重启，
  **改完服务端代码要先 `pkill -f "pkq-server --port 12381"`**，否则真机连的
  还是旧二进制，会误判成“实现没生效”。改客户端补丁后要删掉旧
  `build/libgame_fix28.so` 重新生成，`m5_launch.sh` 会按 md5 自动推送到设备。
- `frida_open_chapter.py` 把注入的 `PM_LayerAbsolvedIland` 挂在 scene z=100，
  而客户端自己的 `PM_LayerBossBoxDetail`（`onBossBoxClick`）只挂 z=2，所以详情
  面板会被岛层完全盖住（UI 树能看到、截图看不到）。验收时用 frida 调
  `CCNode::setZOrder @0x1f2b0d0`（可读反编译地址 0x202b0d0 减 0x100000）把岛层降到
  1，即可让详情层显示并点击；`--close` 摘岛层也可但会移除岛节点回调宿主。
- `state 4` 与 `state 2` 的 UI 都只在**面板创建时**渲染一次，切换 state 必须
  **冷启动客户端**（`bash tools/m5_launch.sh`，约 2 分钟），热重开无效。
- **服务端重启会搞死手机这条会话**：客户端心跳会重连，但不会再发
  `cs_account_login`，此后所有点击都不发命令（日志里一片安静）。改服务端 =
  必须跟一次冷启动，否则会以为“点了没反应”。
- **恢复 db 备份前必须连 `-wal` / `-shm` 一起删**：`data/pkq.db-wal` 里可能还有
  验收轮次的未 checkpoint 页，只 `cp` 主库会让下次 sqlite 打开把旧 WAL 重上来，
  看起来像备份被写坏（本轮踩过；顺序是停服 → `rm -f data/pkq.db-wal
  data/pkq.db-shm` → `cp backup data/pkq.db` → 校验 role/dungeon_clear 再起服）。
- 点击坐标（1080×2340）：挑战 `(532,1872)`、结算确定 `(537,1546)`、
  试炼 `(760,2150)`、世界BOSS 卡 `(540,340)`、**返回箭头 `(990,247)`**；
  **章节岛 Boss 宝箱 `(719,1628)`、详情「领取」左半 `(490,1560)`、详情关闭
  `(1021,770)`**；
  道馆面板 `+` `(323,243)`、买次数对话框 `购买` `(539,1340)`、道馆 `扫荡`
  `(426,725)`（第 1 章卡）、道馆卡片 `挑战` `(439,711)`；
  竞技场面板 `商店` `(250,390)`、竞技场商店页签 `通用` `(94,585)` /
  `转生材料` `(281,585)`、月亮精华卡的价格条 `(868,971)`、
  **多买对话框的 `购买` 在 `(450,1400)`**（不是按钮上沿 1287；右边被
  「光珠助手」浮标盖住，只能点左半边，点中会在 logcat 打 `onMultiBuyClick`）、
  对话框 `✕` `(1004,924)`；
  战报窗 `✕` `(1030,459)`、**宝典入口（主城底栏，`PM_NodeGerHandBookEntry`）`(241,1938)`**、
  宝典 `收藏奖励` `(229,745)`、**宝典右上四钮 `(103,755)` 跨服排行 / `(235,755)` 收藏奖励 /
  `(376,752)` 闪光能力 / `(513,752)` 规则**、排行页翻页 `(152,1771)` 左 /
  `(928,1771)` 右、**排行页四个页签 `(165,662)` 收藏总榜单 / `(415,662)` 总榜周奖励 /
  `(665,662)` 限时收藏 / `(915,662)` 限时奖励预览**（`(290,661)`/`(790,661)` 是标题两侧
  装饰）、**闪光能力页的 8 个系别徽章是圆环布局且会转动**（默认当前系别在正下方大圆
  `(466,1283)` 位置，点一个徽章后它会移到正下方，其余七个换位，所以只记「从顶部顺时针：
  首个是默认的飞行系」，不要记死坐标）、右列 tab `4星` `(970,1135)`、`领取` `(922,826)`、
  宝典窗口 `✕` `(1026,464)`（点两次才退回主城）、
  页签 `当前战报` `(129,550)` / `前回战报` `(312,552)`；面板 `战报` 按钮
  `(241,462)`。**弹窗会盖住下层**，顺序错时坐标落在弹窗上，表现为“点了没反应”。
  动作前先截屏确认当前在哪一层；找不到按钮就跑 `tools/frida_ui_text.py`，
  它按场景树打印 label 文本 + 算好的 `tap=(x,y)`。
- **frida 里调 cocos 的 `NativeFunction` 必须在 GL 线程**（`drawScene` 的
  `onEnter` 里按帧计数：第 1 帧发请求、第 90 帧读回）。在 `setTimeout`/Frida 自己的
  线程里读 `CCArray::count` 会直接把客户端打成 `Fatal signal 7 (SIGBUS,
  BUS_ADRALN)`（本轮踩过，见 `tools/frida_gerbook_state.py` 的注释）。
  纯内存读（`ptr.readU32()`）在哪个线程都行，只有**函数调用**要 GL 线程。
- **别用 frida 强拆 UI 节点**：`tools/frida_close_layer.py` 能跑通枚举，但
  `CCNode::removeFromParent` 之后客户端会崩（本例黑屏）。它只能当“枚举用”，
  不能当“关窗用”；要关窗就冷启动。
- **写帧/推送两条新坑（2026-11-15 世界聊天）**：① `World::AttachTimedPush` 的 writer
  收的是**整帧**（`EncodeResponseFrame(Frame)`），传裸 payload 会让客户端流错位，
  后续 `cs_*` 请求全部超时；② 回包路径已经在 `std::lock_guard<std::mutex> wire(*write_lock)`
  里，`write_all` 不能再取同一把锁（非递归，第一版死锁在 `cs_account_login`）；
  tick 侧 `write_timed` 用 `try_to_lock`，抢不到就丢这一帧并回落 `QueuePush`，不阻塞世界 tick。
- **Frida `attach(包名)` 在这个 build 上会 `ProcessNotFoundError`**（进程明明在）：
  先 `adb shell pidof` 拿 pid 再 `device.attach(pid)`；`tools/frida_open_friend.py`
  已经这么写，报错时可直接 `--pid`。
- **入口节点可能根本不在 CCB 里**：`PM_LayerHome::onResolveCCBCCMenuItemSelector` 里
  `"onFriendClick"` 还在，但主城 CCB 没有那个菜单项 → 点不到，而
  `PM_LayerFriend::create(true)` 照样能建。做法就是本轮的
  `tools/frida_open_friend.py`：`create(true)` + `scene->addChild(layer, 100, tag)`，
  收工时 `--close` 按 tag 摘掉。`PM_LayerFriend` 的 `create` 在运行时 `0x1554fec`。
- **客服图标别点**：主城 `(974,1700)` 打开的是 SDK 的
  `com.qk.plugin.customservice.view.ChatActivity` webview，网络错误页里返回键和返回箭头
  都没用，只能 Frida 里 `Java.choose('com.qk.plugin.customservice.view.ChatActivity', ...)`
  再 `finish()`（按 pid attach，`get_usb_device().attach(name)` 这时候会 `ProcessNotFound`）。
  聊天气泡是 `(1010,1810)`，它开的是 `PM_LayerRoomChatMain`（**语音房**，不是世界文字频道）。
- **`PM_TalkDataSource` 是懒实例化的**：不打开客户端自己的世界消息面板就不会注册
  `0x3141/0x313a`，服务端推过去会在 `SocketClient` 里因查不到 handler 被丢掉
  （`--expect` 一次都命不中）。要收编原面板，起点是让客户端自己 `createWorldMsgPanel`。
- 坐标别再抄文档：`tools/coords.json` + `python3 tools/tap_ui.py --list` /
  `--name guild` / `--flow guild_create --text pkqunion --shot /tmp/x.png`，
  只收录实测生效的带；`m5_launch.sh` 收尾会自动跑 `tools/frida_hide_sdk_popup.py`。
- 模拟器会自己死（qemu 进程消失 → `adb: no devices`）。重跑
  `emulator -avd pkq -gpu swiftshader_indirect -no-snapshot-save -no-audio`
  即可，开机 30s；但 `tools/restart_env.sh` 的 dns 那一步仍会报
  `dns: STILL BROKEN`，不影响后面的 loading 安装。

### 交接（换人 / 换会话）

交接 = **一份开机词 + 三个数字全绿**，不需要口头补充：

1. `HANDOFF_PROMPT.md` 整段复制给新会话（它自带读单、基线命令、任务顺序，
   已对本轮状态：schema v24 / 160 / 130 / 图鉴切片 1 已落地）；
2. 新会话先跑一遍基线（`--self-test` / `ctest` / `vertical_slice` ×2 /
   `persistence_check` ×2），全绿才动手；
3. 真机相关的东西只有 §8 有用（在跑哪个端口、客户端停在哪、会话是否已死）。

会话结束时只改三处：§1（做完什么、验证到什么程度）、§5（下一步的顺序）、
§8（环境）。规格改动只改对应的 `M7_*` / `M8_*`，不要往摘要里塞细节。

### 会话结束时的环境

- **本轮（公会创建原面板真机闭环，2026-11-15）**：**服务端逻辑零改动**（只动了
  `tools/vertical_slice.py` 新增 28r+、新增 `tools/frida_hide_sdk_popup.py`、文档）。
  **`data/pkq.db` 现在有公会**：`guild(1, pkqunion, level 1, owner_role 1,
  owner_name vsh11106)` + `guild_member(role 1)`，角色 1 钻石 `18382 → 18082`。
  12381 跑的是 HEAD 的二进制；但**收工时按规矩把模拟器和 12381 都关了**（宿主 swap
  只剩 1 GB 空闲，开着模拟器跑基线会把世界 tick 拖到 20 s 级）。下次开工：
  `./build/pkq-server --port 12381 --http-ports 80,11010,12380 --advertise-ip 127.0.0.1
  --db data/pkq.db` + `bash tools/m5_launch.sh`，可以直接在 `公会大厅` 接着做。
  基线：build / self-test / ctest 全绿，vs **246 ×2** / pc **178**。
  **本轮三条环境结论**：① SDK 红包浮层是**原生视图**（`android.R.id.content` 子 2，
  [351,814]-[729,1539]），盖住弹窗中央也不是吃素的，点它会拉起用户中心 webview，
  关回来后这一会话就不再发包；`tools/frida_hide_sdk_popup.py` 把它 `GONE` 掉；
  ② 公会名要过客户端敏感词表（`xml/dirtyword_new.xb`，292,393 行），
  `test`/`abc`/`hello` 这些常见词都在里面，失败文案 `20000094`；
  ③ 主城 `公会` 的可点带很窄：`(888,1722)` 进得去，`(888,1746)` 没反应，
  而 `frida_ui_text.py --nodes` 给的是 `(889,1599)`（y 偏约 120）。
- **上一轮（批 5 切片 1：真实竞技场 PVP，2026-11-15）**：`world.cpp` 的 `0x2A31` /
  `0x2A34` 改成拿库里别的 role 行当对手（`Repository::LoadArenaRivals`）+ 名次互换，
  vs **245 ×2** / pc **178**。
- **上一轮（批 4 模块 2 切片 2：加能量 + 家园日志，2026-11-13 09:0x–09:3x）**：
  **改了服务端代码，schema 没动（还是 v32）**（`world.hpp` 两个命令号 + 8 个常量 +
  `kDailyHomeEnergy` + `HomeLogEntry`/`PushHomeLog`；`world.cpp` 两个 handler +
  `OnHomesteadInfo` 的 +0x20 从「角色等级」改成 `energyTimes`（**这是切片 1 的真 bug**：
  `getEnergyTimes` 读的就是那个字节）+ 收获按 `add_energy` 百分比结算 + 种/拔/加能量/收获
  写日志环；`frame.hpp` 两条 +1；`tools/modules/farm.json` 2 个按钮 2 个 decode；
  `vertical_slice.py` 7 条；`persistence_check.py` phase 41 四条）。
  **`data/pkq.db` 的 `homeland_machine` 里 1 号地现在是「种着 + add_energy=20」**，
  真机按过 seed / energy×2 / log：`energy=2/3` → `1/3`，日志 `rows 2 → 3`。
  基线全绿：build / self-test / ctest / vs **213 ×2** / pc **166**。
  客户端**会话活着**，停在**主城**（pid 24916），自建面板已 `--remove`。
  **本轮最值钱的一条**：信息块 +0x20 是 `energyTimes` 而不是等级（`M22` §2.4），
  以及 **`addEnergy` 是产量百分比、`addEnergyStop` 是冷却结束时间**，不是加速计时器。
  ~~另一个确认：**六条家园回包在主城一条都截不到**~~ → **2026-11-13 已翻案**：
  主城入口是 805 种植园建筑，灰掉是 `homeland_build` type 2 = 0；升到 1 并静默
  `cs_homeboss_info` 0x3d55 后，六条回包全部被 `--module farm --expect` 截到
  （`M22` §4.2 / §5.3；vs 实测 212 ×2，旧记 213 是计数偏差）。
- **上一轮（批 4 模块 3 写操作：龙穴闭环，2026-11-13 07:4x–08:1x）**：**改了服务端代码 +
  schema v32**（`repository.cpp` 表 `dragon_island` + `LoadDragonIslands` /
  `SaveDragonIsland` + `kSchemaVersion = 32`；`world.hpp` 五个命令号 + 10 个常量 +
  `DragonIslandAt` / `PushDragonWarUpdate`；`world.cpp` 五个 handler +
  `WriteDragonIslandPart`（25B，别用 29B 的 `WriteDragonIslandRow`）+ 战场帧改读血池；
  `frame.hpp` 五条 +1；`tools/modules/dragon.json` 8 个按钮 6 个 decode；
  `vertical_slice.py` 28h–28o 12 条 + 把 0x3a13 加进推送缓冲 + 28g 豁免第 20 座岛；
  `persistence_check.py` phase 40 六条 + `SCHEMA_VERSION=32`）。
  **`data/pkq.db` 已迁到 v32**，真机按顺序按过 sign / hit20 / war / box1 / buy / unreq：
  `dragon_island 120 = 97082`、`dragon = (battles_used 1, bought 1, box_opened 0x03,
  sign 1, attack 2, damage 2918)`、客户端飘出 `您离开了巨龙遗迹的队列！`。
  基线全绿：build / self-test / ctest / vs **206 ×2** / pc **162**。
  客户端**会话活着**，停在**主城**（pid 23824），自建面板最后一次 `--remove` 之外都已自净。
  **本轮两个坑**：① 攻击帧的岛屿段是 `updatePart`（**25 字节，没有 targID**），用战场帧的
  29 字节 `WriteDragonIslandRow` 会让 `p_reward` 错位 4 字节（`islandState` 直接读成 120）；
  ② `0x3a1d` 只由 `PM_LayerDragonReward` 解析、`0x3a22` 内联在 `PM_DragonManager::
  onServerMsgRecv`（x1 不是 `SerBuffer*`），**这两条在真机上截不到帧**，只能靠服务端
  日志 + 库；0x3a22 的绿字顺带告诉我们这个玩法叫「巨龙遗迹」。
- **上一轮（批 4 模块 3 查询：龙穴，2026-11-13 07:0x–07:4x）**：**改了服务端代码 + schema**
  （`domain.hpp` 新增 `Role::DragonState` + `dragon` / `dragon_dirty` + `DragonToday(day)`；
  `repository.cpp` **schema v31** 表 `dragon` + `LoadDragon` / `SaveDragon` 进 `SaveRole`
  同一事务 + `kSchemaVersion = 31`（忘了改这个常量会让重启报
  `schema version 31 is newer than this binary (30)` 并直接不开库）；
  `catalog.hpp/cpp` 解析 `xml/item/dragonmine`（只收 `enchant` 1..20）与
  `xml/item/dragonBox`；`world.hpp` 新增 0x3a0f/0x3a11 两个命令号 + 10 个常量；
  `world.cpp` 新增 `LocalDayEnd` / `WriteDragonIslandRow` / `WriteDragonRoleRow` /
  `OnDragonInfo` / `OnDragonWarBaseInfo`；`frame.hpp` 加两条 +1 映射；
  `tools/modules/dragon.json` 新模块；`tools/frida_dragon_state.py` 新探针；
  `frida_module_host.py` 的 `decode` 补 `u64`；`vertical_slice.py` 28f/28g 三条；
  `persistence_check.py` phase 39 三条 + `SCHEMA_VERSION=31` + 清库时一并删 `-wal`/`-shm`）。
  **`data/pkq.db` 已迁到 v31**：`dragon` 里角色 1 一行
  `(20261113, plane_level=1, 其余 0)`，是客户端加载时 `TK_SceneLoading` 请求出来的。
  **12381 跑的就是 HEAD 的二进制**（`--http-ports 80,11010,12380 --advertise-ip 127.0.0.1`）。
  基线全绿：build / self-test / ctest / vs **194 ×2** / pc **156**。
  客户端**会话活着**，停在**主城**（`fix28`，pid 23060），自建面板已 `--remove`。
  **本轮两个新坑**：① `frida_module_host.py` 的 `decode` 原来**没有 `u64`**，遇到就把值
  当 0 且不前进游标（`dragon.json` 第一座岛之后整帧错位的根因）；
  ② `persistence_check.py` 只删 `args.db`，上次异常退出留下的 `-wal`/`-shm` 会让
  SQLite 拒绝打开新库（表现为「server did not listen」），现在三个后缀一起删。
- **上一轮（批 4 模块 2：家园种植，2026-11-13 00:5x–01:4x）**：**改了服务端代码 + schema**
  （`domain.hpp` 新增 `Role::HomelandMachine` + `homeland_machines` /
  `homeland_machines_dirty`；`repository.cpp` **schema v30** 表 `homeland_machine`
  + `LoadHomelandMachines` / `SaveHomelandMachines` 进 `SaveRole` 同一事务；
  `catalog.hpp/cpp` 解析 `xml/homeland` 的 Machine / Seed / Product 三组行
  （`home_machines()` / `FindHomeSeed()` / `HomeProductAt()`）；`world.hpp` 新增
  0x4eed/0x4ef3/0x4ef5/0x4ef7 四个命令号 + `kHomeSeedRipeSeconds = 120`；
  `world.cpp` 新增 `WriteHomeMachineRow` / `HomeMachinesOf` /
  `OnHomesteadInfo|Seeding|Harvest|Uproot`；`frame.hpp` 加四条 +1 映射；
  `tools/modules/farm.json` 新模块；`vertical_slice.py` 28c/28d/28e 共 6 条；
  `persistence_check.py` phase 38 三条 + `SCHEMA_VERSION=30`）。
  **`data/pkq.db` 已迁到 v30**：`homeland_machine` 空表（设备上没种成，因为没进家园场景），
  背包里给角色 1 塞了 **5 个种子 30005**（`item` 表）供下次真机试种。
  **12381 跑的就是 HEAD 的二进制**（`--http-ports 80,11010,12380 --advertise-ip 127.0.0.1`，
  这三个 http 端口**必须带上**，否则 SDK 握手失败、客户端卡在 splash）。
  基线全绿：build / self-test / ctest / vs **191 ×2** / pc **153**。
  客户端**会话活着**，停在主城/大世界之间（被 QuickSDK 红包 webview 遮过），自建面板已
  `--remove`。
  **本轮三个环境坑**：① `tools/fake_dns.py` 要用 `15353` 端口起（`restart_env.sh` 的
  DNAT 目标是 `10.0.2.2:15353`；不带参数会绑 5353，DNS 全挂、客户端卡 logo）；
  ② QuickSDK 的「红包」弹窗会盖住主城并吃掉 taps，点「立即领取」会打开本地 stub 网页
  （`local user center stub`），要连按 BACK / 或先别点它；
  ③ frida 脚本里的 handler 偏移用 **Ghidra 地址原值**（`base.add(0x13f02fc)`），
  不要再减 `0x100000`——减了会报 `unable to intercept function`。
- **上一轮（批 4 模块 1：家园主城，2026-11-12 23:5x–2026-11-13 00:2x）**：**改了服务端代码 +
  schema**（`domain.hpp` 新增 `homeland_stage` / `homeland_win_rate` / `homeland_builds` /
  `homeland_dirty`；`repository.cpp` **schema v29** 两张表 `homeland` + `homeland_build`
  + Load/Save，进 `SaveRole` 同一事务；`catalog` 解析 `xml/buildings_up_level` 的等级数；
  `world.hpp` 新增 4 个命令号 + `kHomeBuildLocalType`（rodata dump）+ 价格/结果码；
  `world.cpp` 新增 `OnHomeInfo` / `OnHomeBuild`；`frame.hpp` 加 0x5141/0x5143；
  `tools/modules/home.json` 变成真屏；`vertical_slice.py` 新增 28a/28b/28c；
  `persistence_check.py` 新增 phase 37 + `SCHEMA_VERSION=29`）。
  **`data/pkq.db` 已迁到 v29**（角色 1：`homeland=(1,1,0)`、`homeland_build=(1,4,1)`、
  `(1,6,1)`；金币 42.76M，已花 5000+5000）。
  **12381 跑的就是 HEAD 的二进制**（00:12 由 `pkill` + `tools/m5_launch.sh` 自己起的）。
  基线全绿：build / self-test / ctest / vs **185 ×2** / pc **150**。
  客户端**会话活着**，停在**主城**（商店显示 `LV.1`）。自建面板已 `--remove`。
  **新坑：`--fire` 走 frida 的 JS 线程，那里调 `labelSet` 会 `abort was called`**，
  宿主的 `fire` 因此改成只记账（`pushDeferred`），由回包 hook 一起渲染。
- **上一轮（批 4 前置：模块宿主，2026-11-12 23:2x–23:5x）**：**只动了工具，没动服务端**
  （新增 `tools/frida_module_host.py` 与 `tools/modules/{mail,task,dex,home}.json`）。
  服务端二进制与 22:46 那次一样，`data/pkq.db` 没变，schema 仍 v28。
  客户端**会话活着**（pid 10536），停在宝典闪光能力页，自建面板已 `--remove` 拆干净。
  基线仍全绿：build / self-test / ctest / vs **182 ×2** / pc **147**（本轮没改服务端）。
  **新工具用法**：`~/pkq-venv/bin/python -u tools/frida_module_host.py --module home
  --press info --expect home_info --screenshot /tmp/home.png`；`--press` 收按钮上的字
  （`info` / `entry`），不收坐标。
- **上一轮（批 3 宝典切片 4 闪光能力，2026-11-12 22:2x–23:0x）**：**改了服务端代码**
  （`world.hpp` 新增 0x5AB2/0x5AB4 + `kGerBookFlashPercentPerLevel` + handler 声明；
  `frame.hpp` 加 0x5AB2→0x5AB4；`catalog.hpp/cpp` 新增 `GerProto::enchant_type`、
  `HandbookFlashRowProto` 与 52 行 `xml/ger_handbook_flash` 解析 +
  `HandbookFlashRowsOf()`；`world.cpp` 新增 `OnGerBookAbility`；`vertical_slice.py` 新增
  27h；`ser_buffer.hpp` 给 `WriteBytes` 补注释）。**没有 schema 变更（仍 v28）**。
  **12381 跑的就是 HEAD 的二进制**（22:46 由 `pkill` + `tools/m5_launch.sh` 自己起的）。
  基线全绿：build / self-test / ctest / vs **182 ×2** / pc **147**。
  客户端**会话活着**，停在**宝典 → 闪光能力（超能系徽章）**。
  **`roles_` 只有角色 1 `vsh11106`**（score 22）。
  **新坑：`SerBuffer::WriteBytes` 是 u16 长度前缀的 string writer**，拼原生结构体会
  多出两个字节（本轮 0x5AB4 因此先错了一版）；结构体逐字段 `WriteU8/WriteU16` 即可。
- **上一轮（批 3 宝典切片 3 限时季，2026-11-12 21:0x–22:0x）**：**改了服务端代码**
  （`world.hpp` 新增 6 个命令号 + `kGerBookLimitSeasonSeconds` /
  `kGerBookLimitRankDes` + 4 个 handler 声明；`frame.hpp` 加 0x5AAF→0x5AB1 /
  0x5AB8→0x5ABB / 0x5ABC→0x5ABD；`catalog.hpp` 加 `handbook_rows()`；`world.cpp` 新增
  `LocalWeekWindow` / `WriteGerBookLimitRankRow` / `WriteGerBookRewardBands` /
  `SelfGerBookRankRow` 并把排行聚合抽成 `GerBookRankOf` + `SortGerBookRank`；
  `vertical_slice.py` 新增 27e/27f/27g 三条断言）。**没有 schema 变更（仍 v28）、
  没动 `data/pkq.db` 的已有行**。
  **12381 跑的就是 HEAD 的二进制**（21:52 由 `pkill` + `tools/m5_launch.sh` 自己起的）。
  基线全绿：build / self-test / ctest / vs **181 ×2** / pc **147**。
  客户端**会话活着**，停在**宝典的限时奖励预览页**。
  **`roles_` 只有角色 1 `vsh11106`**（score 22 / 限时 22-797）。
  **坑：本轮模拟器自己死了两次**（qemu 消失 → `adb: no devices`，m5_launch 因此
  挂了 15 分钟；重启模拟器后第一次 m5_launch 又只到 `TK_SceneLoginBackground`,
  需要手动补 `CREATE_ARG=1 ~/pkq-venv/bin/python -u tools/frida_loading_trace2.py`
  才进主城。**重启模拟器后至少跑两次这个脚本再信「M5 FAIL」**。
- **上一轮（批 3 宝典切片 2 跨服排行，2026-11-12 20:0x–21:0x）**：**改了服务端代码**
  （`world.hpp` 新增 `kCmdGerBookRank`/`kScGerBookRank`/`kGerBookRankPageSize` 10 /
  `kGerBookRankZone` 1 + `OnGerBookRank` 声明；`frame.hpp` 的
  `ResponseCommandFor` 加 `0x5AA4 -> 0x5AA6`；`world.cpp` 新增 `OnGerBookRank`
  与 `GerBookRankOf` / `WriteGerBookRankRow`）。**没有 schema 变更（仍 v28）、
  没动 `data/pkq.db` 的已有行**；`vertical_slice.py` 新增 27d（两条断言）。
  **12381 跑的就是 HEAD 的二进制**（20:52 由 `pkill` + `tools/m5_launch.sh`
  自己起的）。基线全绿：build / self-test / ctest / vs **177** ×2 / pc **147**。
  客户端**会话活着**，停在**宝典的跨服排行页**（`PM_LayerGerHandBookRank`，
  重起后只看得到自己那一行：`page=1 rows=1/1 self=1 score=22`）。
  **`roles_` 现在只有角色 1 `vsh11106`**（score 22）：为了看多行榜本轮手动登过
  一个已有账号 `guest`（role 49，score 1），重起后已清空。想看多行榜就照
  `M20_GERBOOK.md` §6 最后那 8 行脚本再登一个会话挂着（不断开），然后关窗重开
  排行页；`roles_` 只在服务重启时清。
  新坐标（1080×2340）：跨服排行 `(103,755)`、翻页左 `(152,1771)`、右 `(928,1771)`、
  排行页关窗 `(1026,472)`。新增工具 `ghidra-scripts/DecompileOne.java`
  （按地址反编译单函数，原因见 `reverse/CODE_MAP.md` §4.7）；临时登录脚本没入库
  （就是 M20 §6 里那 8 行）。
- **上一轮（批 3 宝典切片 1，2026-11-12 18:0x–19:0x）**：**改了服务端代码**
  （`world.cpp` 新增 `OnGerBookInfo` / `OnGerBookTask` / `OnGerBookCommitTask`
  + `OwnedHandbookRows` / `HandbookTaskProgress` / `GerBookTaskReward`；
  `catalog.cpp` 解析 `xml/ger_handbook` 797 行 + `(ger_id, 0)` 与 `label_id` 两个索引；
  `frame.hpp` 的 `ResponseCommandFor` 加了宝典三对非相邻应答号；
  `repository.cpp` schema **v28**（`handbook_claim`）；`domain.hpp` 的
  `Role::handbook_claims`），**12381 跑的就是 HEAD 的二进制**（18:40 由 `pkill` +
  `tools/m5_launch.sh` 自己起的，schema **v28**，日志有
  `[catalog] 83 宝典 collect tasks, 797 图册 rows over 242 spirits / 8 tabs`）。
  基线全绿：build / self-test / ctest / vs **175** ×2 / pc **147**。
  **`data/pkq.db` 本轮被写过**（真机验领取要一条可领的任务）：角色 `vsh11106`(id 1)
  的 5 星精灵从 22 只补到 **30 只**（新插 5011–5018，星 5 级 1），`handbook_claim`
  有 `(1,1401)`（`累计收集30只5星不同形态`，付了 15 万金币 + 300 钻石），
  现在 `role` 里是 `coin=42764615 / diamond=22682`。
  备份 `/tmp/pkq.db.bak_before_gerbook` 是本轮之前的（v28、22 只 5 星精灵）。
  **插 `ger` 行必须在服务端停着的时候做**：`SaveRole` 会用内存里的角色重写 `ger` 表，
  运行中插的行下一次自动存档就没了（本轮踩过一次：任务进度一直 22 而不是 30）。
  客户端**会话活着**，停在**宝典窗口**（截图时没退干净）。
  新增工具 `tools/frida_gerbook_state.py`（GL 线程里发 0x5AA7 + 八个 0x5AA1 再读回）。
- **上一轮（批 2 图鉴切片 2，2026-11-12 16:1x–17:3x，`b9a8906`）**：**改了服务端代码**
  （`world.cpp` 两个 info 重写 + 新增 `OnGatherManualCollectDraw` / `PushPokedexUpdate`；
  `catalog.cpp` 解析 `xml/pokedex_reward` + area 索引 + `ger_handbook_task` 改名；
  `repository.cpp` schema **v27**（`pokedex_claim`）；`domain.hpp` 的
  `Role::pokedex_boxes_claimed` / `SessionState::pokedex_info_sent`；`world.hpp` 常量），
  **12381 跑的就是 HEAD 的二进制**（17:25 由 `pkill` + `tools/m5_launch.sh` 自己起的，
  schema **v27**，日志有 `[catalog] 346 pokedex forms over 104 spirits / 5 areas, 12 boxes`）。
  基线全绿：build / self-test / ctest / vs **172** ×2 / pc **144**。
  **`data/pkq.db` 本轮被写过**（真机验领取需要一只可领的箱子）：角色 `vsh11106`(id 1)
  多了 **tab 2 的 21 只精灵**（现在 22 只，星 5、级 1），`pokedex_claim` 有 `(1,1003)`，
  tab 2 的图鉴宝箱已领（奖励已进背包：钻石 +2000、金币 +2000 万、15814 ×1）。
  备份 `/tmp/pkq.db.bak_before_pokedex` 是本轮之前的（v26、只有 5020）。
  客户端**会话活着**，停在**主城**（冷启动后没再点过任何按钮）。
  新增工具 `tools/frida_pokedex_claim.py`（在 GL 线程里发 0x2D5B 并前后 dump manager）。
  模拟器本轮没死。**12480 上那套 vs 端口已 pkill 干净。**
- **旧记录（批 1 转生，2026-11-12 15:1x–16:0x）**：**改了服务端代码**
  （`world.cpp` 两个 `OnRole*Transmigration` + `DojangChapterState` 的转生门槛 +
  `WriteRoleSnapshot` 第 55 字段 + `ClearedDungeonsOnPage`；`repository` schema v26；
  `world.hpp` 常量与声明；`domain.hpp` 的 `Role::role_rank`），**12381 跑的就是
  HEAD 的二进制**（15:25 由 `pkill` + `tools/m5_launch.sh` 自己起的，schema **v26**）。
  基线全绿：build / self-test / ctest / vs **171** ×2 / pc **141**。
  **`data/pkq.db` 本轮又被写过**（真机验转生要满足条件）：角色 `vsh11106`(id 1)
  现在 **level 50、role_rank 1**，`dungeon_clear` 多了 30001，`dojang_clear` 有 1–10。
  备份 `/tmp/pkq.db.bak_before_intel` 是本轮之前的（v24/v25 时代，会挡住资质那批的验证）。
  客户端**会话活着**，停在 `队伍 → 精灵`（`PM_LayerFormationMain`，上一次tap留下的是
  精灵装备页）。模拟器本轮没死。
  没入仓的 frida 探针（在 `/tmp`）：`rolerank_probe.py`（读 TK_RoleData 的 7 个转生槽）、
  `transmigrate.py`（GL 线程里发 0x27B5）、`dojang_state.py`（读
  `PM_DojangManager+0x80` 的章节→state map）、`ger_dump.py`、`intel_up.py`。
- **旧记录（批 0 收尾：资质 + 进化定案 + 精灵记录修复，2026-11-12 12:5x–15:2x）**：
  **改了服务端代码**（`world.cpp` 的 `WriteGerSnapshot` / `OnGerIntelligencePreview` /
  新增 `OnGerUpIntelligence` + `PushItemCounts` / `PushGerRemoved`、`catalog` 读两张资质表、
  `repository` schema v25 的两列、`world.hpp` 常量），所以 **12381 跑的就是 HEAD 的二进制**
  （15:01 用 `pkill` + 直接 `./build/pkq-server --port 12381 ... --db data/pkq.db` 重启，
  schema **v25**，日志有 `[catalog] 85 资质 levels (1..85), 2 资质 exp items`）。
  **这次重启没跟冷启动，客户端那条会话已经死了**（心跳会重连但不会重发
  `cs_account_login`），下次要真机验先 `bash tools/m5_launch.sh`。
  基线全绿：build / self-test / ctest / vs **168** ×2 / pc **138**。
  **`data/pkq.db` 本轮被写过**（真机验资质需要播数据，已备份到
  `/tmp/pkq.db.bak_before_intel`）：角色 `vsh11106`(id 1) 的妙蛙种子被推到
  **资质 21 / 17000**，喂掉两只祭品（id 49、50），背包多了 20326/20328 的消耗残留
  （现在 20326 = 2）。要回到干净状态就 `cp /tmp/pkq.db.bak_before_intel data/pkq.db`
  （那是 v24，新二进制启动时会自动迁到 v25）。
  真机验证时客户端停在**主城 → 队伍 → 精灵「进化」tab**（那是重启服务端之前的状态）；
  模拟器本轮**自己死过一次**（qemu 消失），已按 §8 的老办法重启。
  frida 侧新增两个一次性探针（在 `/tmp`，没入仓）：`ger_dump.py`（读
  `TK_GerManager+0x168` 的精灵 map）、`intel_up.py`（在 GL 线程里直接发 0x2900）。
- **旧记录（批 0 第二刀：升级/升星，2026-11-12 11:0x–11:4x）**：**改了服务端代码**
  （`world.cpp` 两个 handler + `world.hpp` 常量 + `repository.cpp` 的 `SaveGers`
  对账删除），所以 **12381 上跑的是旧二进制**：要真机验必须先
  `pkill -f "pkq-server --port 12381"` 再 `bash tools/m5_launch.sh`。
  基线全绿：build / self-test / ctest / vs **164** ×2 / pc **133**。
  `data/pkq.db` 未读写（本轮全部验证在 /tmp 的库里）。客户端未冷启动。
- **旧记录（批 -1 自建 UI 面板，2026-11-12 10:0x–10:5x）**：**没动服务端代码**、
  没冷启动客户端。新增 `tools/frida_dev_panel.py`（`CLIENT_HARNESS.md` §9 是规格）。
  基线全绿（build / self-test / ctest / vs **161** ×2 / persistence **130**）。
  客户端仍在**精灵详情页**（pid 11472），面板已 `--remove` 拆干净，
  上一轮点击测试留下的 `TAG 0x504B52` 菜单项也已清除——**自建 UI 一定要自净**，
  否则它会在同一位置、同优先级抢走后面所有点击（本轮踩过，表现为"点了没反应"）。
  服务端 12381 未重启，`data/pkq.db` 未读写。
- **旧记录（客户端代码还原流水线，2026-11-12 06:2x–07:xx）**：**没动服务端代码**、
  没动库、没冷启动客户端。新增 `ghidra-scripts/{DecompileAll,Probe,NoreturnProbe}.java`
  + `tools/{elf_symbol_sizes,decompile_index}.py` + `reverse/CODE_MAP.md`。
  **Ghidra 工程 `reverse/ghidra/`（已 gitignore）现在是"分析完成"状态**（900 s，
  91,819 个函数，无 lock 文件），全库反编译也已跑完（`reverse/code/`，350 s）；
  增量重跑用 `bash tools/decompile_all.sh <类名>`。**停分析必须 `pkill -9 -f ghidra.Ghidra`**
  （`pkill -f analyzeHeadless` 只杀 bash 包装，本轮因此出现过两个分析同时改一个
  工程，已清理并验过工程完好：`-process -noanalysis` + `Probe.java TK_GerManager 1`
  仍报 84,368 个函数）。
  需要的环境变量：`JAVA_HOME=/opt/homebrew/opt/openjdk@21/libexec/openjdk.jdk/Contents/Home`、
  `GHIDRA_HEADLESS_MAXMEM=12G`（默认 2G 不够）。Ghidra 12.1.4 在 `~/tools/`。
- **旧记录（客户端运行时自建 UI 最小验证，2026-11-12 01:0x）**：**没动服务端代码**、
  没动库（`data/pkq.db` 未被读写），只新增了 `tools/frida_overlay_probe.py`。
  服务端 12381 还是上一个二进制（schema v24），未重启。客户端**没冷启动**，pid 7212
  全程存活，仍停在**精灵详情**（`TK_LayerGerCommand`，会话活着）。
  探针建的 label 已全部拆掉（`--remove` 拆了 3 个旧标签 + 1 个新标签，`gone=True`）。
  **遗留**：光环浮层（`光珠助手`）现在是**展开状态**，停在「功能设置」页，盖着屏幕中部
  （y≈900 那行不受影响）。它是 Android `SYSTEM_ALERT_WINDOW` 视图，`KEYCODE_BACK`
  关不掉（BACK 会漏到游戏）；想干净就冷启动。下次跑 `frida_ui_text.py` 或点坐标
  前先确认它没收走触摸。
  全量基线跑过（build / self-test / ctest / vs ×2 / persistence），全绿。
- **旧记录（M17 图鉴切片 1，2026-11-12 00:0x）**：服务端 12381 = 本轮最终二进制
  （schema **v24**，无新表、无写库路径），23:57 由 `pkill` + `bash tools/m5_launch.sh`
  自己起的，`ps eww` 里 `PKQ_*` = 0，启动日志有
  `[catalog] 346 pokedex forms over 104 spirits / 5 areas, 83 collect tasks`。
  客户端冷启动后停在**主城**、会话活着（顶栏 `2.61百万 / 18382 / 1820 / 120/120`），
  `data/pkq.db` 没被本轮动过（两条 info 只读）。
  真机验证不靠面板（进不去，见 §5.0.0）：`~/pkq-venv/bin/python -u
  tools/frida_pokedex_state.py` 直接调面板 `init` 会调的两个请求，输出
  `global n=83 … flags=0000` + `tag1..5 manual=20/22/23/19/20`、`tag2 mask5020=1`。
  协议基线：`vertical_slice` **160** 条 ×2 账号、`persistence_check` 三十一阶段 130 条，
  全绿。想回到「什么都没发生」不需要改库；只想重跑探针就重跑上面那条 python。
- **旧记录（M16 任务切片 5 = 0x4E8C 任务推送，2026-11-11 15:3x）**：服务端 12381 = 本轮
  最终二进制（schema **v24**，无新表），`pkill` 后 `bash tools/m5_launch.sh` 自己起的，
  **不带任何 `PKQ_*` env**（`ps eww | grep -c PKQ_` = 0）。当时客户端冷启动后停在**主城**、
  会话活着（顶栏 `2.61百万 / 18382 / 1820 / 120/120`）；收尾时模拟器已退出，见下面「收尾实测」。
  本轮真机部分用 `PKQ_DAILY_CLOCK=12:45`（只影响服务端窗口判定）：先把 `task` 里
  `40019/40020/40033/40034/40047/40048/40065/40066` 与 `role_daily` 的 key 3/4 删掉
  重来 → 世界BOSS `挑战`（`nanm noon-window challenge ... minute=765`）→ 服务端紧跟
  `push cmd=0x4e8c out=41B`（四行 `3004`）→ **不冷启动**回主城开 `任务`/`每日任务`：
  四张「12：30～13：30挑战一次世界首领 / 可提交」、`活跃值: 320` → 领第一张
  （`task=40065`）→ 卡片「已完成」、金币 `2.11百万→2.61百万`、`push cmd=0x4e8c
  out=185B`（20 个宝箱行）→ 关掉重开面板 `活跃值: 330`、盒子 1 仍是空箱。
  **库**：`task` 里 `40065=(4,1,20261111)`，`40019/40033/40047` 仍可领；`item 20038=330`、
  `role.gold 2614615`、`role_daily=(20261111,3,1)` + `(20261111,2,2000)`。
  **注意**：1) 领取瞬间盒子会放「开箱」动画，截图看起来像变成可领，别拿刚领完那
  一帧当状态（重建面板就回空箱）；2) 「活跃值：N」文本仍然只在面板重建时刷新
  （0x4E8C 不重算它）；3) 任务面板的 ✕ 节点中心 `(1031,492)`（画在 `(1067,437)`），
  `BACK` 会弹退出确认（`取消` `(308,1301)`）。
  想回到「四张都可领」：停服 → `sqlite3 data/pkq.db "DELETE FROM task WHERE task_id
  IN (40019,40020,40033,40034,40047,40048,40065,40066)"` + `"DELETE FROM role_daily
  WHERE key IN (3,4)"`（其他不动；想连活跃度一起回就再
  `"UPDATE item SET count=320 WHERE item_id=20038"`）。
- **同轮侦察（图鉴收藏，2026-11-11 16:4x–18:0x，纯文档）**：`8650930` / `5866bdf`
  只改 `HANDOFF_NEXT.md`，把 `PM_PokedexManager` 三条命令 + 推送的帧、两条记录布局、
  三张表解完；**没有改服务端、没动库、没动客户端**，所以上面那条真机状态仍然成立。
  同一轮在真机上确认了主城底栏 `(241,1938)` 打开的是**宝典**（`cs_gerBook_info`
  0x5AA1 + `cs_gerBook_timeLimitInfo` 0x5AB6，全部是零值桩，所以面板空），
  不是图鉴收藏——入口还没找到，见 §5.0.0。
- **收尾实测（2026-11-11 22:0x）**：12381 仍是上面那个进程（15:55 起、schema v24、
  `ps eww` 里 `PKQ_*` = 0，日志 `/tmp/pkq_srv.log`）；**模拟器已退出**（`adb devices`
  空），客户端那条会话不在了，下次先起模拟器 + `bash tools/m5_launch.sh`。
  `data/pkq.db` 里有四封未领邮件：`6`/`7` 是旧演示，`11`/`12` 是两封赛季结算
  （各 5000 金币，正文都写「第 1 名，累计伤害 1042」）。基线本轮复核全绿：`--self-test` /
  `ctest 1/1` / `vertical_slice` 158 条 ×2（同一 db 两个账号）/ `persistence_check`
  三十一阶段 130 条。
- **旧记录（M16 任务切片 4 = 世界首领时段，2026-11-11 10:0x）**：服务端 12381 = 那一轮
  最终二进制（schema **v24**，无新表），`pkill` 后 `bash tools/m5_launch.sh` 自己起的，
  **不带任何 `PKQ_*` env**（`ps eww | grep -c PKQ_` = 0）。客户端冷启动后停在**主城**、
  会话活着（顶栏 `2.11百万 / 18382 / 1820 / 120/120`）。
  本轮真机用的是 `PKQ_DAILY_CLOCK=12:45`（只影响服务端窗口判定）：世界BOSS `挑战`
  一次 → 日志 `nanm noon-window challenge role=1 day=20261111 minute=765` → 库
  `role_daily=(20261111,3,1)`；冷启动客户端后 `任务` `(829,466)` → `每日任务`
  `(537,528)` 前排四张「12：30～13：30挑战一次世界首领」，`可提交` `(872,806)` /
  第 2/3/4 张约 `(872,1078)/(872,1320)/(872,1556)`（按列表顺序从上往下），
  四张全领：卡片变「已完成」、金币 `114.51千→2.11百万`（+4×500000）、
  `活跃值: 320`、库 `item 20038=320`、`task` 四行 `40019/40033/40047/40065 =
  (4,1,20261111)`。收尾时 `pkill` + 干净 env 再冷启动一次，复验 `活跃值: 320`
  与四张「已完成」都还在（即真机验了持久化）。
  **本次新坐标/坑**：任务面板的 ✕ 按节点中心是 `(1031,492)`（画出来的 sprite 在
  `(1067,437)`，点那儿关不掉）；`BACK` 键会弹「确认退出游戏吗」，`取消` `(308,1301)`。
  想重置本轮状态：停服 → `sqlite3 data/pkq.db "DELETE FROM task WHERE task_id IN
  (40019,40033,40047,40065)"` + `"UPDATE item SET count=255 WHERE item_id=20038"` +
  `"UPDATE role SET gold=114407 WHERE id=1"` + `"DELETE FROM role_daily WHERE key
  IN (3,4)"`（本轮开头就是这四个数：`20038=255`、`gold=114407`、`role_daily` 只有
  `(20261111,2,2000)`；本轮那一场 1042 伤害在收尾时碰上了赛季翻篇，已按 M10 渠道
  变成邮件（`mail=11`，正文「世界首领赛季结束：第 1 名，累计伤害 1042」+ 5000 金币，
  未领），`world_boss` 表因此是空的，不影响那个重置）。
- **旧记录（M16 任务切片 3 = 日常计数器，2026-11-11 08:2x）**：服务端 12381 = 那一轮
  最终二进制（schema **v24**，`role_daily`），`bash tools/m5_launch.sh` 自己起的，
  **不带任何 `PKQ_*` env**。客户端停在**主城**、会话活着（顶栏
  `114.40千 / 18382 / 1820 / 120/120`）。
  真机操作：`签到` → 第 2 天日卡 `(240,690)` → 「补签将会消耗2000钻石」`继续`
  `(500,1410)` → `任务` `(829,466)` → `每日任务` `(537,528)`；列表按状态排序，
  前排是「消耗1000钻」四张，`可提交` 按钮 `(872,806)`。连领后活跃值 **200**、
  盒子 2/3/4/5 全开（盒子 1 是上一轮领掉的，显示空箱）。**库**：`item 20038 = 255`、
  `task` 里 `40013/40014/40015 = (4,1000,20261111)`，`role_daily =
  (1,20261111,2,2000)`，`role.gold 114407 / diamond 18382`。
  **注意**：`活跃值` 标签只在面板重建时刷新（`onResetWnd`），领完卡后要关掉重开
  才看到新数字；客户端**不会**因为服务端推包而重拉 `0x4E87`，所以「状态变了」的
  真机验证一律要冷启动（或下一刀做 0x4E8C）。
  整库备份：`/tmp/pkq-db-before-dailyctr.db`（v23，`20038=90`、盒子 1 已领）。
  想回到「活跃度 0」：停服 → `cp /tmp/pkq-db-before-taskbox.db data/pkq.db`
  （v22，迁移会一路升到 v24）；想把盒子重开：`sqlite3 data/pkq.db "DELETE FROM task
  WHERE task_id BETWEEN 70001 AND 70020"`。
- **旧记录（M16 任务切片 2 = 活跃度宝箱，2026-11-11 06:2x）**：服务端 12381 = 那一轮
  的二进制（schema **v23**）。真机：`任务` → `每日任务` → 盒子 1 `(248,1690)` →
  预览的 `领取` `(505,1375)`（右半边被「光珠助手」浮标盖住）→ `task operate
  task=70001 box=1`、顶栏 `2.23千→114.40千`、盒子 1 变空。`item 20038 = 90` 是
  手动播种的活跃度（日常计数器当时还没做）。
- **旧记录（M16 任务切片 1，2026-11-10 23:3x）**：服务端 12381 = 那一轮的二进制
  （schema **v22**，任务两条命令）。
  客户端停在**主城**、会话活着，任务面板没关（顶栏 `14.40千 / 15182 / 1820 / 120/120`）。
  真机操作：`任务` `(829,466)` → `个人成就` `(776,532)` → `战无不胜6` 的 `领取`
  `(883,807)`（同一行位置的 `战无不胜4` 是探针时代领的）→ 弹「获得钻石*500」、
  卡片变绿字「已领取」、钻石 `14682 → 15182`；库 `task` 两行 `(1,20088,4,1)` /
  `(1,20090,4,1)`。`每日任务` 页签 `(537,532)` 是 76 条 + 活跃值宝箱。
  **客户端不会再发 `0x4E87`**（面板重开只读缓存），所以「重登后还在」靠
  `persistence_check` 阶段 27/28/29 验。
  本轮模拟器自己死过一次（`adb: no devices`，m5_launch 卡在
  `- waiting for device -`），用
  `$HOME/android-sdk/emulator/emulator -avd pkq -writable-system -no-snapshot
  -no-boot-anim -gpu swiftshader_indirect` 起回来（约 45s）再跑 m5_launch 就好。
  整库备份：本轮**没有**做迁移前快照（v21 → v22 只新建一张空 `task` 表，
  没有删改任何旧列；想回到切片 3 就把 `task` 表删掉并把 `user_version` 写回 21）。
- **角色等级被拉到 12**（2026-11-09）：`vsh11106` 原来是 5，为了探「副本」入口
  改成了 12（`update role set level=12 where id=1`，改前备份在
  `/tmp/pkq-db-before-level.db`）。结论是等级不是卡点，见 §5.2.3；想复现旧状态
  就 `cp /tmp/pkq-db-before-level.db data/pkq.db`（记得先停服）。
- **旧记录（勇气鼓舞收尾，2026-11-10 14:5x）**：客户端当时停在主城：
  顶栏 `14.40千 / 9382 / 1820 / 120/120`。当时在「世界BOSS」面板上验的：买卡后面板是
  `已鼓舞 / 全体加攻 +5%`、血条 `1.09千/20.34千`（5.37%）；赛季翻篇后再进面板是
  `未鼓舞 / +0%`、新赛季 `0/20.34千`、`距离战斗阶段还剩 00:52:20`。
  本轮真机买了两张卡（第 1 张金币 3000→+1%，第 2 张钻石 98→+5%），服务端日志：
  `nanm buff role=1 tier=1 percent=1 price=3000 currency=2 badge=+100 gold=9298
  diamond=9480 badge_total=820` / `tier=2 percent=5 price=98 currency=1 badge=+1000
  gold=9298 diamond=9382 badge_total=1820`；打一场 `造成伤害 1.09千`（= 1042×105/100）
  → 金币 +109。冷启动后面板仍是 `已鼓舞 / +5%`（`sc_nanm_open` 的 `+0x4a`/`+0x4c`）。
  随后赛季在 tick 里翻篇（14:20，日志 `season settlement mailed 1 of 1 participants` +
  `board reset`）：未领的宝箱变成邮件（`mail=10`，`金币*5000`，正文「世界首领赛季结束：
  第 1 名，累计伤害 1094…」），真机领取后顶栏金币 `7.19千 → 14.40千`；同时鼓舞被清掉，
  冷启动进面板是 `未鼓舞 / 全体加攻 +0%`、新赛季 `0/20.34千`、`距离战斗阶段还剩 00:52:20`。
  库：`role.gold 14407 / diamond 9382 / badge 1820 / pvp_point 100 /
  nanm_buff_percent 0 / pvp_day 20261110`，`world_boss` 空，
  `world_boss_season.end_time` 是未来时间（tick 翻篇已写回），`mail` 只剩两封旧演示邮件（id 6/7）。
  **坐标**（本轮实测）：世界BOSS 卡 `(540,340)`、面板左下鼓舞卡 `(110,1570)`、
  对话框三张卡 `(228,1388)/(540,1388)/(852,1388)`（**中间那张被「光珠助手」浮标盖住
  一半，要点 `(430,1250)`**，点偏了会把助手面板弹出来）、对话框 `✕` `(994,644)`、
  `挑战` `(540,1760)`、结算 `确定` `(540,1580)`。
  整库备份：`/tmp/pkq-db-before-buff.db`（v18 → v19 迁移前）。
- **旧记录（邮件产出渠道那一轮，2026-11-10 11:2x）**：顶栏 `12.29千 / 9480 / 720 / 120/120`。
  那两封邮件都是真机领的：① 「竞技场每日结算」（`mail=8`，库 `pvp_day=20261109`
  + `pvp_used=4` → 冷启动登录就自动发，信封红点自己亮）；② 「世界首领赛季结束」
  （`mail=9`，真机打一场 `world_boss=(1,vsh11106,1042,0)` **不点宝箱**，停服把
  `world_boss_season.end_time` 改成过去 → 再冷启动，启动日志
  `mail delivered role=1 mail=9 source=nanm-season` + `board reset`，走的是离线
  `InsertMail`）。
  真机观察：**徽章顶栏 label 会比推送晚一帧**（领完竞技场邮件时还显示 700，
  下一次货币推送后才变 720）；钻石/金币是即时的，不是服务端问题。
  **邮箱/详情坐标**：信封 `(95,1810)`、列表 `查看` `(889,647)`、
  详情 `领取` `(540,1480)`、面板 `✕` `(1032,334)`。
  整库备份：`/tmp/pkq-db-before-mail-channel.db`、`/tmp/pkq-db-before-season-mail.db`。
- **客户端旧记录（道具增量同步那一轮，2026-11-10 09:2x）**：竞技场商店
  买过 2 个月亮精华（「拥有」110→**80**），第 2 次买完**不重登**开背包看到
  `20018 ×1 → ×2`（`0x2975` 真机验），最后返回主城看顶栏
  （`7.19千 / 9400 / 700 / 120/120`）。竞技场打过 3 场（新的一天，`剩余次数` 已回
  `15/15`，`距离下次领奖` 也重新计时）。赛场 `(984,2119)` →
  竞技场卡 `(540,340)` → `商店` `(250,390)`，返回箭头 `(990,247)`；
  结算页 `确定` 的命中区在 `(540,1580)`（不是 1500），排名弹窗 `确认` 在
  `(500,1425)`。
  本轮模拟器又自己死过一次，`$HOME/android-sdk/emulator/emulator -avd pkq
  -writable-system -no-snapshot -no-boot-anim -gpu swiftshader_indirect` 起回来
  （`-no-snapshot` 会丢掉快照，开机后必须重跑 `m5_launch.sh`）。**注意
  `m5_launch.sh` 会自己起服务端**（`nohup ... > /tmp/pkq_srv.log`），所以改完代码
  重启后先看 `pgrep -f "port 12381"` 和 `lsof -p <pid> | grep pkq_srv.log`，
  别对着自己那份 `/tmp/pkq_*.log` 找日志。
  **道馆的真机状态**：第 1 章（枯叶）和第 2 章（彩虹）已通关，卡片都是 `扫荡`；
  第 3 章（红莲）是 `挑战`；背包里有 `7804/7230/7805/7270` 各 1。
  服务端一重启就必须重跑 `bash tools/m5_launch.sh`（本轮模拟器中途死过一次，
  重跑 `emulator -avd pkq -writable-system -no-snapshot -no-boot-anim
  -gpu swiftshader_indirect` 30s 就能回来）。
- **道馆进度也在 `data/pkq.db`**：`dojang_clear` 两行 `(role 1, 1)`、`(role 1, 2)`
  （真机打出来的，不是夹具）；v12→v13 迁移前的整库备份在
  `/tmp/pkq-db-before-dojang-fight.db`。
- **道馆演示状态已写进 `data/pkq.db`**：`tools/seed_chapter_progress.py
  --db data/pkq.db --account vsh11106 --through 1006` 给 id=1 的角色写了 27 行
  `dungeon_clear`（三章…六章的 27 个副本，全 3 星）并把 `highest_stage` 提到 6；
  改前整库备份在 `/tmp/pkq-db-before-dojang.db`。这是打开道馆第一座（枯叶）的
  前置，**不是**作弊代码——写的就是 `cs_battle_challenge` 会写的那张表。
- **验收脚本已加闸门**：`vertical_slice.py` / `persistence_check.py` 现在拒绝
  跑在 `12381` 上（那是手机在用的库）。这个库里还留着历史遗留的几十个
  `vsi*` / `guest_*` 角色，别再往上写；要测就起临时服 + 临时 db。
- **商店已真机验**（2026-11-08）：樱桃果 500 金币，顶栏 `6.00千 → 5.50千`；
  限购计数走 `shopGoodsCanBuy @0x1e61b60`（`TK_ShopGoodsItem+0x1c` 上限，
  `-1` 无限；`+0x20` 已买），服务端 `world.cpp` 的 `cs_shop_buy` 回包同字段序。
- **世界BOSS 数值已去魔法数**：血量池 `NanmMaxHp()` = `ScaleStat(boss.hp, lv) × 12`
  = 20,340（`kNanmBossHpScale`，表里查不到专门的 nanm boss 表，只在
  `themeboss_boss` 里映射 spine；回退值 20000；赛季行 `max_hp != 0` 可钉死）。
  每场奖励 = `damage_dealt / 10` 金币（`kNanmGoldPerDamage`，受剩余血量池封顶），
  并且回包 u32 里带的就是**实际发出去的数**，结算面板不可能虚报。
- **邮件已真机验**（`30e381a`、`32cf920`）：信封 `(100,1828)`、`查看` `(889,647)`、
  `领取` `(538,1437)`、`批量领取` `(538,2006)`、奖励弹窗 `确定` `(538,1380)`、
  详情 `关闭` `(538,1194)`、面板 `✕` `(991,358)`。分类页签 = 系统 / 邀请请求 / 私人，
  1 号箱就是「系统」。红点在**重开面板**后才会清零（客户端只在自己发
  `cs_mail_info` 时刷），不是 bug。**系统邮件详情页只有一个按钮**：有奖励时是
  「领取」（0x2C8E），无奖励时写着「关闭」但实际绑 `OnClickDelete` → 发
  0x2C90 把邮件删掉（真机两次确认）；标题栏的 ✕ 才只关窗。
  批量领取后客户端会先 `removeALLMessage` 再弹窗，所以列表会瞬间清空、
  红点滞后，重开面板才回正。
- `12381` 现在跑的就是本轮最终二进制（62 字段 + 0x2782 推送），真机已验顶栏。
  以后再改 `sc_role_info` 记得 pkill 重起，否则会误判成“没修好”。
- **新签到真机坐标**（2026-11-10 实测）：主城顶部 `签到` 图标 = `PM_NewDailyEntry`
  `(692,466)`；`frida_ui_text.py --nodes` 里的 `PM_DailyEntry (168,466)` 是旧的
  「每日签到」113 面板，别点错。面板 `✕` `(1018,497)`、当月 10 号卡 `(440,840)`、
  9 号卡 `(243,807)`，补签对话框「继续」`(538,1404)` / `✕` `(1018,848)`
  （截图附件按 923×2000 显示，乘 1.17 才是设备坐标）。
  签/补签完面板里卡片先变「可领取/无变化」，**关掉再开**（重发 0x4206）才显示
  「已签」+ 新的 `累计签到`——客户端的瞬时状态，不是服务端漏存；补签/签到的
  奖励弹窗被签到面板盖住（`TK_MessageList::showMessageDetail` 父节点是 null），
  奖励已到账（顶栏/背包/库都对）。
- **新签到切片 3 的真机坐标**（2026-11-10 实测，设备 1080×2340）：签到入口
  `(692,466)`、面板 `✕` `(1026,488)`、月奖 `领取` 那只手 `(935,1750)`（点上去是
  `0x420E`；同一位置往上 40px 是透明区，点了没反应）、月奖进度/图标行在
  `y≈1630`（`0/2` `(650,1633)`、`8000` `(832,1631)`、碎片图标 `(928,1631)`，
  点碎片图标会开道具详情，不是领取）、抽奖入口（777，ChipNum=0 时显示 `x0`）
  `(109,1444)`、`规则` `(773,1445)`。**7 天箱和喂养按钮在本 CCB 里点不到**
  （见 `M15_DSIGN.md` §6.9），真机验收用 `tools/frida_dsign_box.py --cmd seven|feed`。
  面板成员偏移表在 `PROTOCOL_REAL.md`「追加十三」，查 UI 用
  `tools/frida_ui_text.py --nodes` + `tools/frida_dsign_state.py`（后者直接读
  `PM_NewDailyRewardDataManager` 的 3 个奖励数组与月份行）。
- **旧记录（M15 收尾，2026-11-10 19:2x，schema v21）**：`cs_shop_buy` 有
  `MoneyType 11`（充 `role.pvp_point`），`PushCurrency` 多一帧 `0x27C3`，七个发奖点
  后面都跟一帧 `0x2975 sc_item_new`；邮件侧有 `World::DeliverMail` /
  `SettleRoleMailbox`（竞技场每日结算）/ `SettleNanmSeasonBoard`（赛季结算）
  与 `Repository::InsertMail`（离线投递），`GrantRewards` 把 `20006`/`20041` 当货币；
  鼓舞侧 0x3075 → 0x3076 + `0x3088` 推送 + `role.nanm_buff_percent`（v19）；签到侧
  0x4206/0x4208/0x420A/0x420C/0x420E/0x4210 + `daily_sign`(v20) / `dsign_progress` /
  `dsign_month`(v21)。当时的库事实（金币 14407 / 钻石 14182 / `daily_sign` 七行 /
  `dsign_progress=(1,7,20261110)` / `dsign_month=(1,202611,1)`）已被 M16 那几轮覆盖，
  只作历史参考；**别再照它重置库**，以本文件顶部「本轮」那条和 `data/pkq.db` 为准。
  那一轮的整库快照：`/tmp/pkq-db-before-dsign3.db`（v20 → v21 前，完整）、
  `/tmp/pkq-db-before-dsign.db`（v19 → v20 前）、`/tmp/pkq-db-before-buff.db`（v18 → v19 前）、
  `/tmp/pkq-db-before-arena-shop.db`、`/tmp/pkq-db-before-item-push.db`、
  `/tmp/pkq-db-before-mail-channel.db`、`/tmp/pkq-db-before-season-mail.db`。
- **旧记录（星级刚加那一轮）**：`vsh11106` 当时 `highest_stage=1` 且 `dungeon_clear`
  是空的，副本界面只显示章节、perfect 为空；现在 `highest_stage=6`、`dungeon_clear`
  27 行（三章…六章全 3 星，`seed_chapter_progress.py` 写的）。章节战斗的敌人是
  `chapter_<id>` 里的副本刷新（第 1 章 = 阿柏蛇 lv1），结算数字与更早的
  “妙蛙种子 lv1 / 15 条日志”不同，看到别当成回退。
- **旧记录（M15 切片 3 收尾，2026-11-10 19:2x）**：客户端停在**主城**（顶栏
  `14.40千 / 14182 / 1820 / 120/120`），会话活着；服务端是那一轮二进制（schema v21）。
  签到面板验完就关掉了，没留下弹窗。
- **旧记录（M5 时代）**：客户端 `fix27`（md5 `64e87d88f2ceff93a39505c58d798c50`）停在
  **队伍 → 布阵（阵型）界面**，显示 `有效星级: 5`；那个界面的返回箭头点不动，
  要回主城只能冷启动。服务端重启过的会话是死的（客户端只会重连发 `0x271d`，
  不会重发 `cs_account_login`），**动手前先 `bash tools/m5_launch.sh`**。
- Frida 现在按名字找不到进程（`enumerate_processes` 里没有 app），要
  `d.attach(<pid>)`（pid 用 `adb shell pidof`）；模块名是 `libgame.so`，不是
  `libgame_arm64.so`（那是本地那份的改名）。
- `nanm_ranks_` 现在从 db 读，**重启不再丢榜单/领奖标记**；
  验证直接用 `python3 tools/persistence_check.py`（自起自停，不碰 12381）。

---

## 9. 上下文纪律

- 一个会话 = 一条命令：实现 + 断言 + **当场提交**，然后换会话。
  历史教训：`01a1aa79` 真机验证完成后被 60 MB 请求体上限打死，成果没提交就丢了。
- 会话超过 ~40 MB 就主动换，别等超时。
- 交接只更新本文件的三节：§1 现状 / §5 下一步 / §8 并发状态。
