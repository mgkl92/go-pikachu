# ARM64 真机确认清单

> 口径：本清单只收**必须用活着的原客户端确认**的项目——入口能否点进去、面板能否画出来、
> 动画/场景能否播放、推送能否当场刷新、协议形状/模板 ID 是否被客户端接受、是否 SIGSEGV。
> **纯服务端数值调整**（伤害公式、成长、奖励、概率、AI 等）不在此列，改完跑服务端基线即可。
> 当前可用客户端：本机 arm64 AVD（`pkq`，no houdini）+ fix27/28；
> 基线（当前，见 `HANDOFF.md`）：`build` / `--self-test` / `ctest` / `vertical_slice`
> **577** / `persistence_check` **543**；schema **v86**（2026-12-22 收口）。下文中
> 各条记录引用的 `287/…/418`、`266`、`v37..v52` 为当时切片的历史基线。
> 2026-12-20 B4 尾 3（技能冷却持久化 /
> 战场剩余命令 / Type-105 拆行）与 2026-12-19 B1–B6、B4 尾（含装配/改装）、C1 真机
> 验收完成，A 区 16 项全勾；2026-12-21/22 arm64 补验 B7 原 UI：M35 查看他人、114 成就、
> M15 旧签到、M37 公会成员面板与弹劾列表、M38 公告/口号写帧、M39 公会动态日志面板、
> M40 加载阶段符文争夺信息帧、M41 装备升/降装原 UI、M42 好友添加列表标签页帧、M43 好友搜索帧、M44 王者Boss折扣券帧、M45 拳动信息帧、115 分解炉、
> 103 合成炉全部子面板、109 商店面板/双刷新/种子列表/支付页刷新、404 膜拜任务卡/刷新/挑战/领奖、
> 家园任务大厅/悬赏/状态机/魔藤/兑换通过；`cs_home_up_stage 0x5145` 与 110 联系GM
> 原 UI 不可达（均附反编译 + 真机证据留档，见下方记录）。

图例：`[ ]` 待验，`[x]` 已验。每一项的完成标准均为“在原面板/真实客户端中操作成功，
无 SIGSEGV，画面/数值与库一致；不能用 frida 直接 `create` 面板代替原入口，除非该项
明确是在还入口债”。

---

## A. 已实现并完成 arm64 真机确认（16 项）

### A0 扭蛋 / 宝箱商店

- [x] **A1 扭蛋面板真实闭环**（`M27_GACHA.md` §6，2026-12-17 真机验收）
  - 入口：主城 `(428,970)` → 原 `PM_LayerNewEgg`（客户端实发 `0x2EE7/0x2EEF/0x2EEB`）。
  - 确认：三卡顺序 `24001/24002/24100`、价格 `400/4000`、免费次数
    `[0,0,0,0,0,0,5,1]`；点精灵球单抽 `(918,1019)` 走原动画与
    `PM_LayerCardBoxShow`「恭喜主人获得」并收精灵入包；物品免费 5 次、钻石免费 1 次、
    物品单抽/十连（精灵球 11→10→0）、钻石单抽/十连（扣 400/4000）、卡2/3 免费与付费
    （24002/24100）均打通；货币/道具顶栏与背包即时刷新。
  - 持久化：服务端重启 + 客户端冷启动后三 tab 免费计数保持（物品免费 5、钻石免费已用），
    抽到的精灵与装备保留（`ger` 50→52、item 15618/15714/16623/16716 各 1）。
  - 本轮修复并真机复验：`SaveItems` 删除归零行（重启不复活）；道具栈耗空发
    `0x297b sc_item_delete_notify`（顶栏/背包不再留零计数幽灵行）；抽到精灵推
    `0x28ea sc_ger_new_list`（背包精灵 51→52 且带「新」标记）；`0x2976/0x297b/0x27c3/0x4e8c`
    改为回包前 pre-push（面板当场重绘）。
  - 证据截图：`artifacts/egg_panel_20261217.png`、`egg_single_card_20261217.png`、
    `egg_item_ten_popup_20261217.png`、`egg_item_drained_20261217.png`、
    `egg_diamond_ten_popup_20261217.png`、`egg_final_restart_tab{0,1,2}_20261217.png`、
    `bag_after_delete_notify_20261217.png`、`bag_spirits_after_restart_20261217.png`、
    `bag_spirits_after_pull_20261217.png`、`bag_trainer_equip_20261217.png`；
    服务端日志见 `NEXT_STEP.md` 2026-12-17 A1 条目。
  - 工具：`tools/frida_ui_text.py --nodes`、`tools/frida_module_host.py`、
    `tools/coords.json`。

### A1 副本 / 战斗链

- [x] **A2 副本扫荡**：`cs_battle_dungeon_raids 0x27E6 → 0x27E7`（2026-12-17 真机验收）
  - 入口：`frida_open_chapter.py` 直开 `PM_LayerAbsolvedIland`（主城 303 入口仍是 A7）→
    绿岛 `(540,1550)` → `PM_LayerDungeonUnit` → `--close` 摘注入层 → 阿柏蛇
    `(660,1480)` 详情 → `扫荡` `(346,1454)` → 确认 `(470,1430)`（按钮中心被光球助手
    浮标遮挡，点左侧生效）。
  - 确认：3★ 副本 30001 可扫荡，弹 `TK_LayerSweep`「扫荡完成」并显示
    `训练师经验*12 / 金币*12`；顶栏体力 120→119 即时刷新、金币 +12；详情剩余次数
    29/30→28/30→27/30，DB `dungeon_attempt.used` 1→2→3；服务端重启 + 客户端冷启动后
    27/30 与 119/120 保留。3★ 门槛由客户端 `PM_LayerDoungenDetail::onResetWnd`
    仅 3★ 显示扫荡 + vs 断言（非 3★ 返回 4）覆盖。
  - 本轮修复：`p_reward` 补第三张 `p_ger_view` 列表（`onSetReward` / `sc_fight_reward`
    都读 `u16 ger rows`）；扫荡回包 `u8` 是每日次数扣减（客户端从 `leftTime/restTimes`
    减，不是体力），改为发 1；金币/体力改为回包前 pre-push；vs 第 10i 加「帧完整消费」
    断言（A2 收尾时 270 ×2，A3 后为 **271 ×2**）。
  - 证据截图：`artifacts/dungeon_sweep_confirm_20261217.png`、
    `dungeon_sweep_done_20261217.png`、`dungeon_sweep_after_20261217.png`、
    `dungeon_sweep_after_restart_20261217.png`；日志见 `NEXT_STEP.md` 2026-12-17 A2 条目。
- [x] **A3 星级宝箱**：`cs_battle_star_reward 0x27E9 → 0x27EA`（2026-12-17 真机验收）
  - 入口：`frida_open_chapter.py` 直开章节岛 → 绿岛 `(540,1550)` →
    `PM_LayerDungeonUnit` → `--close` 摘注入层；底部 `PM_NodeChapterReward` 宝箱
    `(969,2063)`（6/6 星，显示「6星关卡宝箱」预览）。
  - 确认：预览弹窗显示 金币*10.00千 / 徽章*100 / 钻石*100 / 装备神石*3；点「领取」
    左侧 `(440,1381)`（按钮被光球助手浮标遮住右半边）→ 走真
    `0x27e9 in=4B -> 0x27ea out=36B`，回包前 pre-push `0x2975 out=48B` /
    `0x277d` / `0x277f` / `0x27c3`；屏幕依次飘「获得徽章*100 / 获得金币*10000 /
    获得钻石*100 / 获得装备神石*3」，底部宝箱图标即时变灰（打开空箱），顶栏钻石
    `8882 → 8982`、金币 `2.61百万 → 2.62百万`；DB `chapter_reward(1,1001,claimed=1)`、
    `gold=2624765 / diamond=8982 / badge=1920`、`item 20002=3`。
  - 重领：再点宝箱弹原预览但按钮为禁用「已领取」，不重发 `0x27e9`，DB/货币不变；
    服务端直接重领回 `status 2` 由 vs 10d「a second claim is refused」断言覆盖。
  - 重启保留：服务端重启 + 客户端冷启动后重新进入 `PM_LayerDungeonUnit`，宝箱图标
    保持打开空箱、顶栏 `2.62百万 / 8982` 与 DB 一致；点开仍显示「已领取」。
  - 本轮修复：0x27EA 真实格式是 `u8 status + u16 领后 rewardState 位图 + u16 行数 +
    行数 × p_reward_info2`（旧回包把 chapterId 当 echo、漏行数，客户端按乱掉的
    `PM_LayerDungeonUnit::onServerMsgRecv case 0x27ea` 解析）；`cs_battle_info` 末尾
    `starRewarded` 改回持久化位图（旧硬编码 0，冷启动图标复原）；道具/货币改回包前
    pre-push。vs 10d 改解析并加 1 条 `cs_battle_info` 位图断言 → **271 ×2**；pc 阶段 5
    在重启断言里加 `battle_info starRewarded == 1`（183 不变）。
  - 证据截图：`artifacts/star_box_preview_20261217.png`、
    `star_box_claimed_20261217.png`、`star_box_claimed_again_20261217.png`、
    `star_box_after_restart_20261217.png`；日志见 `NEXT_STEP.md` 2026-12-17 A3 条目。
- [x] **A4 章节 Boss 宝箱**：`cs_battle_obtain_boss_reward 0x27F1 → 0x27F2`（2026-12-17 真机验收）
  - 入口：`frida_open_chapter.py` 直开章节岛 → 绿岛上的 Boss 宝箱
    `CCMenuItemImage (719,1628)` → 原 `PM_LayerBossBoxDetail` 弹出「本章最终boss：
    果然翁 7★ / 推荐等级：1」，奖励 金币 500.00千 + 牧神的芦笛/面具/铁甲/山羊角/
    图腾/黄金之心 + 木材×60 + 石头×60。注入岛层 z=100 盖住客户端 z=2 的详情层，
    验收时用 frida `CCNode::setZOrder` 把岛层降到 1（不注入回包）。
  - 确认：状态码 4 时按钮为「领取」`(545,1562)`（左半 `(490,1560)` 避开光球助手）→
    走真 `0x27f1 in=5B -> out=88B`，回包前 pre-push `0x2975 out=324B` /
    `0x2976 out=14B` / `0x277d` / `0x277f` / `0x27c3`；屏幕飘「获得金币*500000、
    牧神的芦笛*1、牧神的面具*1、牧神的铁甲*1、牧神的山羊角*1、牧神的图腾*1、
    牧神的黄金之心*1、木材*60、石头*60」，宝箱图标即时变空箱；DB
    `chapter_reward(1,1001,claimed=1,boss_claimed=1)`、role gold `2624765→3124765`、
    item `10313..10318=1`、`20072 10000→10060`、`20073 0→60`。
  - 重领：再点宝箱打开详情只显示「已领取」，不重发 `0x27f1`，DB/货币不变；服务端
    直接重领回 `status 2` 由 vs 10e「a second boss claim is refused」覆盖。
  - 重启保留：服务端重启 + `m5_launch.sh` 冷启动后主城顶栏显示 `3.12百万 / 8982 /
    1920 / 120/120`；`frida_open_chapter.py` 重开章节岛点宝箱仍「已领取」且不重发
    `0x27f1`，`sc_battle_progress` 状态保持 5。
  - 本轮修复：`sc_battle_progress` 的 `hasBossReward` 实为 boss 宝箱状态码
    （4=可领、5=已领、6=未就绪），旧发 1/0 使详情走默认/已领取分支且不挂领取回调；
    0x27F2 补 `u16 rewardRows + rewardRows × TK_RewardData/p_reward_info2`（旧回包
    缺行数/奖励行，客户端越界读行数）；领取奖励/货币改回包前 pre-push。vs 10e
    改读状态 4→5 与完整奖励行（含整帧消费），pc 阶段 5 同步 → 基线仍 **271 ×2 /
    pc 183**。
  - 证据截图：`artifacts/boss_box_island_20261217.png`、
    `boss_box_detail_20261217.png`、`boss_box_claimed_popup_20261217.png`、
    `boss_box_claimed_detail_20261217.png`、
    `boss_box_after_restart_20261217.png`、
    `boss_box_after_restart_main_20261217.png`；日志见 `NEXT_STEP.md` 2026-12-17 A4 条目。
- [x] **A5 下一章解锁 / 切页**：`sc_battle_progress` 每页一行 frontier + 末尾页提示（2026-12-18 真机验收）
  - `sc_battle_progress` 改为**每页一条前沿行** `{u8 type, u16 dungeonId, u16 chapterId, u16 dungeonCount}`：
    `chapterId` = 下一个已解锁未通关副本所在章节，`dungeonId` = 该副本，`dungeonCount` =
    该章已通关数；整页清完时回 `last_dungeon_id + 1`。第三章奖励列表改按全部有星章节独立聚合，
    末尾补 `u8 0` 页提示（客户端只认 1=普通页 / 2=群岛页，0 保持当前页签）。
  - 真机：重置 role 的副本/奖励后，从原 `PM_LayerDungeonUnit` 详情点「挑战」
    `(548,1454)` 打通 30001、30002（两场均 3 星，各扣 1 体力，服务端日志
    `battle ... dungeon=30001/30002 win=1 stars=3`）；重新打开章节岛即刻显示
    「第1章 [普通]妖精世界 6/6」「第2章 [普通]海洋漂流 0/6」「尚未解放 / 未到达」。
    切困难页签 `(967,332)` 显示困难第1章 0/30 解锁、第2章起未解放，切回普通保持；
    点第2章进入自己的副本层（皮宝宝 / 叉字蝠，30/30，`cs_battle_info(1,1002)` 24B）。
  - 重启保留：服务端重启 + `m5_launch.sh` 冷启动后重开章节岛，第1章 6/6、
    第2章 0/6 仍在；随后恢复验收前 db（角色 1 `highest_stage=6` / 27 条 3 星记录），
    冷启动后章节岛显示第5/6章 24/24、第7章 0/30、第8章尚未解放。
  - 断言：`vertical_slice` 新增 `battle_progress` 4 元组 + 尾字节消费检查、
    每页 frontier 起点/推进/换章断言、`cs_battle_info(1,1002)` 双节点断言；
    `persistence_check` 新增「chapter 2 frontier survived the restart」→ 基线升为
    **vs 272 ×2 / pc 184** 全绿。
  - 证据截图：`artifacts/a5_before_chapter1_20261218.png`、
    `a5_ch1_dungeons_before_20261218.png`、`a5_fight1_round_20261218.png`、
    `a5_fight1_result_20261218.png`、`a5_ch1_dungeons_after30001_20261218.png`、
    `a5_fight2_result_20261218.png`、`a5_ch1_dungeons_after30002_20261218.png`、
    `a5_after_chapter1_complete_island_20261218.png`、`a5_hard_tab_20261218.png`、
    `a5_normal_after_ch1_20261218.png`、`a5_ch2_dungeons_20261218.png`、
    `a5_after_restart_ch2_20261218.png`、`a5_final_island_ch7_20261218.png`；
    日志见 `NEXT_STEP.md` 2026-12-18 A5 条目。
- [x] **A6 真战斗动作流 / 伤害排名**：`sc_fight_request` 以真实动作流回放（2026-12-17 真机验收）
  - `WriteStructDatas` 不再发 mode 0 空流，而是写 2 个单位（我方 slot=1 / 敌方
    slot=0xFF，`+0x40` 填双方真实总伤害）、按 `BattleResult.log` 重建动作流
    （回合标记 `10`、攻击 `21`、受击 `51` + 负 HP delta，致命标 `0x30`），末尾
    `win`。`+0x48 harm` 恒 0（它是精灵特效 id，非 0 会让客户端 SIGABRT）。
  - 真机路径：章节地图 → 阿柏蛇详情 → 决斗 `(744,1454)` → `0x27de` →
    真实战斗场景（第1回合/第2回合、攻击与受击特效、HP 条）→ 胜利结算
    `妙蛙种子 288 (100.0%)`、3星、训练师经验12、金币12；无 SIGSEGV/SIGABRT。
  - 证据截图：`artifacts/a6_fight_round1_20261217.png`、
    `a6_fight_action_20261217.png`、`a6_result_rank_20261217.png`；
    日志见 `NEXT_STEP.md` 2026-12-17 A6 条目。
  - 测试：`vertical_slice` 新增 `read_fight_action(s)` 解码器并改 5 处断言
    （2 单位、动作数、攻击/受击/回合标记、`extra` 与 HP delta 对账）；`persistence_check`
    的武道馆/竞技场/龙穴解析同步 → **vs 271 ×2 / pc 183** 全绿。

### A2 入口 / 图鉴 / 宝典

- [x] **A7 主城「冒险」原入口**：不再隐藏 `PM_AbsolvedEntranceWnd`，原按钮直接进章节岛（2026-12-18 真机验收）
  - 根因：`fix28` 把 `PM_AbsolvedInterface::allowShow` 补成返回 `false`，于是
    `PM_LayerCommand::initFunctions` 的 `bindEntry2Target(303, +0x1d8)` 跳过
    `createEntryDialog`，主城底栏中间只剩 `size 0` 空节点。恢复原版 `allowShow=true`
    后，`PM_AbsolvedEntranceWnd` 的 CCB 按钮（`ccbfiles/obj_function_entrance1_1.ccbi`
    + `_2.ccbi`，带人物图标）挂到 `(540,2119)` 并正常响应点击。
  - 工具改动：`tools/patch_client_loading.py` 删除 `allowShow->false` 补丁（其余
    `setRoleHeadFrame` / CAS / `--m6` / `--m6b` / `--m10` 不变）；重新生成
    `build/libgame_fix28.so`（md5 `f127602273adbec7dfbd5a871069a338`）；`m5_launch.sh`
    冷启动 `M5 PASS (error get=0)`。`frida_open_chapter.py` 仅保留作辅助直开。
  - 真机路径（无 frida 注入面板）：冷启动主城底栏出现「冒险」按钮
    `PM_AbsolvedEntranceWnd (540,2119)` → 真实点击打开原 `PM_LayerAbsolvedIland`
    （第5/6章 24/24、第7章 0/30、第8章尚未解放，`0x27d9 out=124B` 来自登录）→
    点第7章节点 `(540,488)` 发 `0x27db in=3B out=80B` 进入原 `PM_LayerDungeonUnit`
    （绿毛虫等 30 个节点，0/30）→ 点首个副本 `(268,1821)` 打开原
    `PM_LayerDoungenDetail`（绿毛虫、推荐等级16、消耗体力1、挑战/扫荡/决斗）→ 关闭
    `(988,770)` → 返回箭头 `(1003,390)` 回章节岛 → 章节岛返回 `(116,325)` 回主城。
    全程无 SIGSEGV/SIGABRT，DB 未改动（`highest_stage=6`、27 条 3 星记录不变）。
  - 证据截图：`artifacts/a7_main_entry_20261218.png`、
    `a7_chapter_island_20261218.png`、`a7_chapter7_dungeons_20261218.png`、
    `a7_dungeon_detail_20261218.png`、`a7_returned_main_20261218.png`；日志见
    `NEXT_STEP.md` 2026-12-18 A7 条目。
- [x] **A8 图鉴面板入口与刷新**（2026-12-18 真机验收）
  - 根因：`PM_LayerCampaign::initSelectGer` 把 HUD 节点 `m_pNodeChat1` 藏起来做新手引导，
    只有 `PM_LayerCampaign::onResetWnd` 会恢复，序章场景没人 dirty 层 → 图鉴按钮不在屏上。
    `tools/patch_client_loading.py` 三处补丁：`0x13DC728` 在 `eventType4` 后调 `onResetWnd`
    （HUD 恢复）；`0x1767FF0` 在 `PM_LayerPokedex::create` 入口先 prime
    `PM_PokedexManager::getInstance()`（对齐正常 loading 序的回调注册顺序）；
    `0x1766D04` 给 `onResetWnd` 的 tab 槽加 null 守卫。另恢复 `0x1E4CDC0` 的
    `pushLayer` 第三参为 `mov w2, #0`（旧补丁误当 addChild tag）。
  - 真机路径（无 frida 注入面板）：`bash tools/m5_launch.sh` → 点主城 `(540,1900)` →
    HUD 上真实出现图鉴按钮 → 点 `(95,1182)` 打开原 `PM_LayerPokedex`：服务端
    `0x2d59 in=0B -> out=30B`、`0x2d54 in=1B -> out=147B`（tag5 20/20）；切 tab
    `(45,400)`/`(45,570)` 各发一条 `0x2d54`（tag1/tag2）。给 role 1 播 20 个 area5
    `gerlight` 后 `light=2006(20/20,1)`，点领取 `(890,1838)` → `0x2d5b in=4B -> out=28B`
    + 推送 `0x2d57`（及 `0x2975/0x277d/0x277f/0x27c3`），DB `pokedex_claim` 落行、
    role1 `gold 3124789→53124789`、`diamond 8982→13982`；重启后仍是已领取。
  - 证据截图：`artifacts/a8_main_hud_natural_20261218.png`、
    `a8_pokedex_open_natural_20261218.png`、`a8_pokedex_tab1_20261218.png`、
    `a8_pokedex_tab2_20261218.png`、`a8_pokedex_tab5_claimable_20261218.png`、
    `a8_pokedex_claim_done_20261218.png`；日志见 `NEXT_STEP.md` 2026-12-18 A8 条目。
- [x] **A9 宝典残留**（2026-12-18 真机验收）
  - 服务端：schema v36 新增 `handbook_read(role_id, ger_id, rank)`；`0x5AA3` 每行
    `red` = 拥有且未读；`cs_gerBook_ger` 0x5AAD `{u32 gerId, u16 rank}` → `0x5AAE`
    （回显 header + 剩余红点 tab 列表）；新精灵入包推送 `0x5AAC` + 当前 tab 的 `0x5AA3`，
    部门闪光等级提升推 `0x5AB5`（快照前后对比，`MailDrawReward` 发精灵时触发）。
  - 真机：主城 `(241,1938)` 开原 `PM_LayerGerHandBookMain` → tab5 有红点 → 点开带红点的
    格子发 `0x5aad in=6B -> out=12B`，`handbook_read=(1,5020,0)`，红点当场消失；
    发一封带 5040 精灵的邮件并领取 → 服务端 `0x5aac out=15B` / `0x5aa3 out=36B` /
    `0x5ab5 out=10B`（炎系 dept=2 level=2），开着面板的 tab5 即时多出该行；重启服务端
    + 冷启动后 tab5 仍无红点、5040 仍在。
  - 证据截图：`artifacts/a9_gerbook_tab5_red_20261218.png`、
    `a9_gerbook_detail_20261218.png`、`a9_gerbook_tab5_read_20261218.png`、
    `a9_gerbook_before_push_20261218.png`、`a9_gerbook_after_push_20261218.png`、
    `a9_gerbook_flash_fire_lv2_20261218.png`、`a9_gerbook_flash_after_push_20261218.png`、
    `a9_gerbook_after_restart_tab5_20261218.png`。

### A3 家园 / 种植尾巴

- [x] **A10 收获奖励弹窗尾巴**（`M22_HOMELAND_FARM.md` §7.1，2026-12-18）
  - 真机验收补丁：`PM_HomeSteadMachine::isMature` 只认 `endSecond == 0`，服务端 tick
    到期后把 DB `end_sec` 清 0 并推 `0x4ef9 sc_homestead_update_machine`（24B 行）；
    `get_info`/朋友信息/拒绝行按同一 `HomesteadMachineForWire` 归一化，否则到期地块永久
    停在「不生长也不成熟」，点击不发 harvest。`persistence_check` phase 41a 验 timed
    push + DB + 收获（pc 190 → 192）。
  - `sc_homestead_harvest 0x4ef6` 在 24B 机器行后补 5B 奖励模板
    `{u8 type=1, u32 amount=coin}`（`coin = harvest*(100+add_energy)/100`）；
    未熟/空地块拒绝同样带 `{1,0}`。`vertical_slice` 28e 改读该块，`persistence_check`
    phase 38/41 校验到手金币 == 奖励块 amount；基线 build/self-test/ctest 全绿。
- [x] **A11 地块解锁**（`M22_HOMELAND_FARM.md` §7.2，2026-12-18）
  - 先改 `get_info`/`friend_info` 按 DB `homeland.unlocked` 只下发已解锁前缀（默认
    1 行、六块全解锁仍 6 行不出现第 7 行）；`cs_homestead_unlock_machine 0x4ef1→0x4ef2`
    顺序解锁（2→6），错误走 `0x4eec` 单 u8 toast（2 非下一块 / 3 等级 / 4 钻石 /
    5 已解锁 / 6 非法），成功扣 `needDiamond` 并落库。
  - 测试：vs 助手验等级 3/已解锁 5 拒绝；persistence phase 37 验六块解锁跨 SIGKILL
    与 v36→v37 迁移（旧行保留、五列默认值）。
- [x] **A12 朋友家园**（`M22_HOMELAND_FARM.md` §7.3，2026-12-18）
  - `0x4eef→0x4ef0` 回 `u32 roleID + 37B 信息块 + 已解锁地块`，`0x4f04→0x4f05`
    回朋友日志；离线角色走 `Repository::LoadRoleById`（`ResolveHomeRole`）；未知角色
    toast 7。`addenergy 0x4eff` 可对朋友地块生效并消费 actor 每日次数，日志行带
    actor 名字。`vertical_slice` 28f'' 验朋友信息/种植/访客加能量/日志两行；
    persistence phase 41b 验离线朋友守护与冷却跨 SIGKILL。
  - 真机朋友家园入口需前置 `cs_home_get_friend 0x5149→0x514A`（8 行建筑等级 + 好友等级）
    与 `cs_home_cirrus_info 0x5152→0x5153`（暂无星云模型，回 `u32 0 + u16 0`）；
    从自家种植园右箭头 `(1026,691)` 进入「guest_3的种植园」，点地块打开原
    `PM_LayerMachineInformation`（截图 `artifacts/a12_friend_*_20261218.png`）。
- [x] **A13 家园合成**（`M22_HOMELAND_FARM.md` §7.4，2026-12-18）
  - `0x4f0b→0x4f0c` 下发 **64 条**可点配方（36 条 xml 目标同时有 item+general +
    28 条 mega 碎片→成品：7210..7280→7010..7080、7801..7820→7501..7520，need 80）；
    `0x4f09→0x4f0a` 回单 `u8 status` 0/1/2，目标精灵 `PushGersNew`、道具
    `GrantRewards+PushItems`，扣料并 `SaveRole`。vs 校验四分支与 map；persistence
    phase 41b 验合成出的 7010 背包与 5010 精灵跨 SIGKILL 保留。
- [x] **A14 守护精灵 / 交配**（`M22_HOMELAND_FARM.md` §7.5，2026-12-18）
  - `0x4efa→0x4efb` `{u64 gerUID}` 设/清守护，非法 toast 10，成功写
    `homeland.monster_uid` 并广播 `0x4f07 {roleID,type,star,skin}`；
    `0x4efc→0x4efd {u32 target}` 要求目标有守护且不在冷却（错误 7/8/9），成功
    self `mating_times++`、target `cool=now+3600`/`add=10`、广播 `0x4f06`；
    `get_info` 信息块守护/交配字段按 DB 读。vs 校验非法 uid/推送/交配/冷却拒绝；
    persistence phase 41b 验两角色 homeland 行跨 SIGKILL 一致。

### A4 龙穴 / 转生

- [x] **A15 龙穴面板入口/渲染**（`M23_DRAGON.md` §7 / `M24_GUILD_PLANE.md` §4）
  - 2026-12-18 真机：`时空要塞(0x2c4) → 巨龙遗迹 → 进入战场(540,1958)` 发 0x3a23，
    服务端 pre-push 0x3a12 后回 0x3a24，原 `PM_LayerDragonMain` 打开，无 SIGSEGV
    （规则页确认玩法为 5 小首领 + 1 隐藏大首领；`xml/item/dragonmine` 20 行模板
    全部载入 catalog）。根因是旧帧把 targID 发成 `100+nature`，`init` 用
    `(targID-1)` 索引 5 个 CCB 槽越界；改为 `targID = nature = 1..6` 后修复。
  - 画面显示 5 个首领（100% 血条）、大首领倒计时、`龙灵宝箱`、`伤害排名` 面板、
    `造成伤害 +50% / 受到伤害 -50%` 文案节点，与 DB（`dragon_island` 空→满血）和
    0x3a10/0x3a12 帧一致；截图 `artifacts/a15_dragon_panel.png`、
    `a15_dragon_rank.png`、`a15_dragon_plane_entry.png`、`a15_dragon_rules.png`。
  - 基线：build / self-test / ctest 1/1 / vs **287 ×2** / pc **192** 全绿（schema v37）。
- [x] **A16 转生入口与 UI**（`M19_TRANSMIGRATION.md` §3.3，2026-12-18 真机验收）
  - 入口：主城 `队伍(94,2119)` → 训练师头像 `(81,272)` → `PM_LayerFormationTrainerEquip`
    → `转生` `(287,1167)`；`onRevive` 发 `0x27b7`（28B 七槽）→ `PM_LayerMainTrainerRank`
    「训练师转生」面板三行全勾 `(50/50)/(0/0)/(27/1)`，`转生` 按钮 `(540,1737)` 可点。
  - 点按钮发 `0x27b5`（4B status=1）→ 日志 `role do_transmigration rank 0 -> 1`、
    客户端紧接发 `0x27d9 cs_battle_progress`（证明读到 `0x27b6` 且 rank=1），DB
    `role.role_rank=1`；截图 `artifacts/a16_trainer_rank_panel.png`。
  - `试炼(798,2119) → 道馆(540,750)`：第 11「烟墨道馆」显示「挑战」，第 12「绿岭」
    `通关转生后普通副本第30章解锁` 仍锁；`artifacts/a16_dojang_ch11.png`。
  - 重启服务 + 冷启动后 `0x27f5 out=46B`、客户端 `TK_RoleData+0x1a4=1`，烟墨仍「挑战」；
    `artifacts/a16_dojang_ch11_after_restart.png`。无 SIGSEGV，基线不变（vs 287 ×2 / pc 192）。

---

## B. 后续切片与真机验收（均已落地；不可达项留证）

> 这些功能协议/服务端可先做并用 `vertical_slice`/`persistence_check` 验；
> 但首次接入原面板、首次出现新协议帧/新模板 ID 时必须上 arm64 一次。

- [x] **B1 扭蛋剩余三条**（`cs_box_item 0x2EE1`、`cs_box_item_multi 0x2EED`、
  `cs_box_shopboxdtl 0x2EF4`；2026-12-18 协议/持久化断言 + arm64 真机原面板验收通过，schema 仍 v37）
  - 协议：`0x2EE2` / `0x2EEE` = `u8 status, u16 n, n×{u8 wire_type, u32 value}, u16 itemId`
    （status 1 成功 / 2 拒绝仅 1 字节；`wire_type` 1 金币 / 6 装备道具 / 7 精灵）；
    `0x2EF5` = 9 × u32（三张卡×三档 `LocalDayEnd(now)` 日刷新时间）。
  - 奖励模型：`xml/item` Type 24 无概率列，服务端按 id 家族自建确定性池
    （21510 金币×1000；11..17 同星 Type 50..55；21..26 同星非闪光精灵；70..76 Type 94/95；
    134..137 Type 95；158..161 Type 94；其他 `100*star` 金币），多开合并同类行并 pre-push
    道具/新精灵/货币，礼盒库存由客户端用尾部 itemId 自删（不推 0x297b/0x2976）。
  - 真机证据：背包 `(282,2119)` 礼盒页开 84×1（`0x2ee1 in=2B -> out=10B`，金币 +500）
    与 81×2 一键开（`0x2eed in=6B -> out=10B`，金币 +1000，库存 2→0）；登录 `0x2ef4 in=0B ->
    out=36B`，`tools/frida_shopdtl_state.py` 读出 3×3 个 `1797609600`；主城扭蛋面板回归正常；
    截图 `artifacts/b1_bag_box_20261218.png`、`b1_box_single_popup_20261218.png`、
    `b1_box_multi_popup_20261218.png`、`b1_egg_panel_20261218.png`；基线 **vs 293 ×2 / pc 194**，
    规格 `M27_GACHA.md` §2.6/§2.7/§4.4/§6。
- [x] **B2 活动中心 / 日常系统**（2026-12-19 协议/持久化断言 + arm64 真机原面板验收通过，schema **v38**）
  - 协议：`0x2E7D → 0x2E7E` = `u16 n, n×{u32 activityID, string frame, string name,
    u16 activityType, u8 opeNum, u8 isSpecial}`（固定 10 个 FunctionManager id
    `0x1F6/0x1F5/0x202/0x1FE/0x1FA/0x1FC/0x1F9/0x1FD/0x1FF/0x208`，即 xml/activatys
    的 502/501/514/510/506/508/505/509/511/520；frame=`btn_event_001..010.png`，
    `activityType=1`，`opeNum=0`，**`isSpecial=1`** 让行留在 eventList 供 `getOpeNum`
    使用，但不再让 `PM_ActivatyMainLayer` 为内置函数重复建 config 入口节点）；
    `0x2E86 → 0x2E87` = 回显 id + 完整零值长帧（`u8 type, string, u16 unitCount,
    u32 start, u32 stop, u16 valueCount, u8, u8`）；`0x2EA9 → 0x2EAA` = `u8 isSign,
    u8 signDay, u8 isGetBox, u8 isEmperor, string emperorName`；`0x4971 → 0x4972` =
    `u32 status, u16 n`；`0x5A45 → 0x5A46` = 回显 1B，仅 `param==2` 追加
    `u32 startTime, u32 endTime, u16 unlockLevel`；`0x2649 → 0x264A` = 5×u32 0。
  - tvcard（`0x1FA`）：`0x3AFD → 0x3AFE` = `u32 activityID, u32 endTime, u16 nCards,
    nCards×(u8 isTurnOver + PM_RewardInfo), u16 nCosts, nCosts×PM_RewardInfo`；
    `0x3B00 → 0x3B01` = `u8 status + u16 cardCount` + 四张卡 + 选中卡；服务端给 4 档
    金币卡（1000/2000/3000/5000）、1 行 50 钻消耗、7 天窗口，选中即发奖 + `0x277D`，
    坏下标回 `status=2, count=0`。
  - 日常口径：`0x2790 → 0x2791` `{u32 BuyConinValue=30000, u16 mutiBuyCoinTimes=10}`；
    `0x279A → 0x279C`（`ResponseCommandFor` 补映射）`u8 status, u8 type, u16 field1,
    u16 coinBuyTimes, u16 n, n×(u32 value, u16 crit)`，`type=5` 招财（写 `coinBuyTimes`，
    vip0 `coinbuymax=2`，`coinbug` 阶梯 1 钻/次，第三次 status 3）、`type=1` 体力多买；
    `0x278E → 0x278F` `{u8 status}`（1 成功 / 2 满 / 3 已领 / 4 非法）；
    `0x2EA7 → 0x2EA8` `u16 n` + 4×`{u32 startTime, u32 enTime, u8 energy=60, u8 isGet}`
    （当天 00:00–24:00，领过 `isGet=2`）。
  - 落库与任务：schema **v38** `role.coin_buy_times`，快照字段 31 `setCoinBuyTimes`；
    `role_daily` key 14 招财次数 / 15 领体力次数 / 16 领体力槽位位图；条件 `2012`
    读 key 14（日常 40022/40036/40050/40068 与成就 20068–20076），条件 `130` 读
    key 15（日常 40025/40039/40057/40077）；招财推 `0x4E8C` + `0x277D/0x277F`，
    领体力推 `0x2782` + `0x4E8C`。顺手修 `OnRoleGetEnergy` 位图误用
    `AddDailyCounter(mask|bit)`（加法 delta 会被重复累加，改为只加单个 bit）。
  - 真机证据（arm64 AVD）：主城 `活动 (418,466)` 打开 `PM_ActivatyMainLayer` 默认
    `TK_LayerEventChangeCoin` 招财页；`招财一次 (530,2040)` 发
    `0x279a in=3B -> out=14B` + pre-push `0x277d/0x277f/0x27c3/0x4e8c(77B)`，
    飘「招财成功，获得了金币30000。」，剩余次数 2/2→1/2；第二次买后 0/2，第三次
    客户端直接弹 VIP 次数上限对话框（无新请求），`(1023,870)` 关闭；点顶部第二个
    入口 `(306,394)` 打开 `TK_LayerEventRecoveryEnergy`（休息中+四道菜），点鱼盘
    `(130,1520)` 发 `0x278e in=1B -> out=1B` + `0x2782(6B)` + `0x4e8c(41B)`，鱼变
    鱼骨；冷启动后主城顶栏金币 `53.17百万→53.23百万`、体力 `120/120→180/120`、
    招财页仍 `0/2` 且红字提示、体力页鱼骨仍在；`logcat` 无 SIGSEGV。
    截图 `artifacts/b2_activity_zhaocai_20261219.png`、`b2_zhaocai_buy1_20261219.png`、
    `b2_zhaocai_limit_20261219.png`、`b2_energy_panel_20261219.png`、
    `b2_energy_claimed_20261219.png`、`b2_after_restart_main_20261219.png`、
    `b2_zhaocai_after_restart_20261219.png`、`b2_energy_after_restart_20261219.png`；
    基线 **vs 299 ×2 / pc 197**。注：领体力与买体力/好友体力一致可溢出 120 挂机上限
    （status 2 保留）。
- [x] **B3 其余高命中桩对应的原面板**（2026-12-19 协议/持久化断言 + arm64 真机验收通过，schema **v39**）：
  `0x2D51 cs_gather_get_list` → `0x2D52`（请求 `u8 kind`；回包 `{u8 kind,u16 count,n×u32}`，
  **不是**旧通用 5×(u16,u32)）：kind 1 已拥有精灵去重 `shape*10000000+gerId`，shape 夹在
  1..3（`PM_MMOCampaignManager::getGerAnimationByGerIDByShape` 只认 1..3；大于 3 会落
  空 spine 路径，`PM_AbsolvedEntranceWnd::init` / `spSkeleton_create` SIGSEGV，已真机踩到并修）；
  kind 2/3 已拥有道具 id；kind 4 空；kind 5 载入 `xml/role_head_frame` 1..117。
  `0x608E cs_pkqBook_bit_flag` → `0x608F` 查询 + `0x6090 cs_pkqBook_set_bit_flag` → `0x6091`
  设置，回 `{u64 key,u8 value}`（客户端真实解析器是 `PM_CommonDataManager::sc_pkqBook_set_bit_flag`；
  `sc_pkqBook_bit_flag` 本身是空 `ret`）；`0x4015 cs_maintask_bit_flag` → `0x4016` 查询 +
  `0x4017/0x4018` 设置，回同形（`TK_TutorialManager` 教程功能位，开局问 key 1/4）。
  两类位图落 schema **v39** 新表 `role_flag(role_id,kind,flag_key,flag_value)`，kind 1/2；
  v38→v39 迁移 + `persistence_check` phase 50（SIGKILL 保持 + 回环 set/get + 旧库迁移）。
  `0x348B cs_race2_knockout_fighter` → `0x348C`（请求 `u32`；回 `u16 20` 行 = 4 区 ×5，
  每行 2 个 `arena_fighter` + 时间/比分/`fight_rec_id`/`fight_type=30+area`/双方 dice=6，
  side 0 为本人、其余 `KingRival`；客户端按 `fight_type%10==area` 过滤）；
  `0x38A8 cs_trumpet_recent_list` → **`0x38AD`**（不是 +1，`ResponseCommandFor` 已映射；
  请求 `u8 kind`，回 `{u8 kind,u16 0}`，本服无喇叭历史表）；
  `0x41A3 cs_trainerRear_info` → `0x41A4`（请求 `u8 which`，回 `{u8 1,u8 which,u16 count,rows}`；
  产蛋行取前两只精灵、expiry=now+600；孵蛋列表空）。
  - 断言基线：`vertical_slice` 新增 B3 7 组（gather 五种 kind、flag 读写回环、20 行淘汰赛、
    喇叭、rear info）共 **300 ×2**；`persistence_check` **200**（含 phase 50 与 v38→v39
    迁移）；`--self-test` / ctest 1/1 / build 全绿。
  - 真机证据（arm64 AVD，1080×2340，冷启动 `M5 PASS (error get=0)`，无 SIGSEGV）：
    服务端日志实测六条全部有真实回包——`0x2d51 in=1B` ×5：out **291/139/139/3/471B**
    （kind 1..5 全部命中）、`0x608e in=8B -> out=9B` ×5、`0x348b in=4B -> out=2622B` ×4、
    `0x38a8 in=1B -> out=3B` ×2、`0x4015 in=8B -> out=9B` ×2、`0x41a3 in=1B -> out=26B` ×2。
    原面板：主城头像 `(100,300)` → 个人信息 `(176,1457)` → 头像设置 → `头像框`
    `(316,878)`，原 `PM_ChangeHead` 画出 15 张头像框（`0x2d51 kind 5` 的 117 帧数据流），
    截图 `artifacts/b3_change_head_20261219.png`、`b3_head_frames_20261219.png`；主城
    `培育室 (631,1938)` 打开 `PM_LayerBroodMain`，产蛋栏显示双亲精灵与 10 分钟倒计时，
    截图 `artifacts/b3_brood_20261219.png`。
  - 不可达原面板（无 Frida 伪造回包/无删节点）：`PM_LayerKingRaceGroup` 入口在
    `PM_LayerKingRaceInterface::createEntryDialog` 返回 0，真机 `赛场` 菜单只见
    竞技场/3V3/华丽大赛/异星战场/排位赛/海洋的珍宝；`TK_LayerHornBtn` 不在当前运行场景树，
    `TK_LayerHornMain::create` 调用方只有 `TK_LayerHornBtn::onChatClick/Click2` 与道具使用；
    `PM_NodePkqBookEntrance` 在 `PM_LayerHome` 为 `[hidden]`（`PM_PkqBookManager::getOpenState`
    当前为关闭态，且 `PM_LayerPkqBookMain` 需 `0x6082` 回包才建）；`0x4015` 消费方
    `TK_TutorialManager` 无独立面板、随开局加载自动请求。以上由协议断言 + 真机实收帧覆盖。
    实测坐标写入 `tools/coords.json`（`main_city.brood/role_info`、`role_info_panel`、
    `change_head_panel`）。
- [x] **B4 飞机技能/升级**（schema **v40**，B4 尾升至 **v43**）：`0x39D3 cs_carlos_plane_uplevel → 0x39D4`
  （请求 `[]`，回 `u8 status`：0 成功 / 1 无下一级 / 2 材料不足；按 `xml/item/megaaircraft`
  当前模板的 `<updateneed>` 扣 `20007` 金币 / `20008` 钻石 / 其余背包道具，成功后
  `karos.plane_level` 走到 `nextid`；客户端在 `0x39d4` 成功后 `setPlaneLevel(getNextID())`）、
  `0x3A08 cs_carlos_use_plane_skill → 0x3A09`（请求 `u8 pos, u32 arg1, u32 arg2`；成功
  status 0 回 `u8 pos + u32 useTime`，拒绝只回 1B：2 无效 / 3 被动 / 4 冷却中 / 1 未报名）；
  技能行按 Type 105 道具 `23101..23415` 推导（`level=(id/100)%10`、`family=id%100`，
  同族取最高等级、按 family 排序最多 4 槽，`skill_id = level*1000 + family`；`0x39e5`
  9B/行 `{u8 pos, u16 skill_id, u32 use_time, u16 cd}`），`plane_level` 同时决定
  `0x39e5/0x39e0` 的 `fly`（模板 id）与 `speed`（`megaaircraft` speed）；
  新增列 `karos.plane_level`（v39→v40 `ALTER TABLE ... DEFAULT 1`，`LoadKaros`/`SaveKaros`
  补齐，旧库默认 1）；skill 冷却时间存会话状态 `KarosPlaneState`，重连清零（记录取舍）。
  - 断言基线：`vertical_slice` B4 3 组（技能成功+冷却/被动/无效、升级扣费/换机、贫穷拒绝）
    共 **303 ×2**（两个 fresh DB）；`persistence_check` phase 51（升级 + SIGKILL 后
    `plane_level`/技能行/背包道具/钱包保持）与 v38→v40 迁移（含 `role_flag`/`plane_level`）
    共 **202**；build / `--self-test` / ctest 1/1 全绿。
  - 真机证据（arm64 AVD，1080×2340，冷启动 `M5 PASS (error get=0)`，无 SIGSEGV）：
    `frida_goto_plane.py` 开原 `PM_LayerUnionPlaneSign` → 仓库/升级面板，真机点
    `升级 (540,1915)` 发 `0x39d3 in=0B -> out=1B`、日志
    `karos plane uplevel role=1 status=0 plane=2 next=2 gold=48236974 diamond=12780`，
    原面板滑翔机 → 直升机，截图 `artifacts/b4_plane_upgrade_before_20261219.png`、
    `b4_plane_upgraded_20261219.png`；`0x39df` + `0x39e4 → 0x39e5` 打开
    `PM_LayerKarosMain`，三个 `PM_NodePlaneSkillButton` 画出 1001/1002/1006（`等级:1`），
    点第二个技能 `(999,1560)` 发 `0x3a08 in=9B -> out=6B`、日志
    `karos use plane skill role=1 pos=2 args=0/0 status=0 useTime=...`，原按钮灰化并出现
    240s 倒计时与进度圈，截图 `artifacts/b4_skill_used_20261219.png`。实测坐标写入
    `tools/coords.json`（`plane_warehouse_panel.upgrade_plane`、`karos_war_panel.skill_slot2`）。
  - **B4 尾（2026-12-19，schema v41）**：`0x3a06 cs_carlos_plane_select → 0x3a07
    {u8 status}`（请求 `u8 planeID`；0 = 生效/静默，1 = 拒绝 toast）、
    `0x3a31 cs_carlos_plane_change_plane → 0x3a32 {u8 status}`（请求 `u64 itemUID`；
    1 = 解锁成功，2 无道具，3 未知钥匙，4 已拥有；`limit==1` 叠加 7 天，其余永久）、
    `0x3a33` 推送 `[u16 n + n×{u8 planeID,u32 validTime,u8 specialDisplayType}]`
    （`validTime=-1` 永久；选中的展示飞机写 `karos.special_display_type` + `0x3a33`）。
    新增 `KarosState::plane_valid`（`std::map<uint16_t,int64_t>`）与
    `special_display_type`；schema **v40→v41** 加 `karos.special_display_type` 列与
    `karos_plane(role_id,plane_id,valid_time)` 表（幂等迁移；`OnKarosInfo` 末尾刷新推送）。
    断言：`vertical_slice` B4 尾 7 项 tail_checks（选飞机/7 天限时/永久/已拥有/未知钥匙/
    状态推送/重连保持）→ 总计 **309 ×2**；`persistence_check` phase 51b（DB
    `karos_plane`/`special_display_type` + SIGKILL 后 `0x3a33` 仍带解锁/再选成功）+
    v38→v41 迁移断言 → 总计 **208**；build / `--self-test` / ctest 1/1 全绿。
  - 真机验收（arm64 AVD，原 `PM_LayerUnionPlaneSign`，无 Frida 伪造回包/删节点）：
    临时 seed `role.level=40`、`karos.plane_level=6` 与钥匙 `20085/20093/21040/20054`
    各 1；`frida_goto_plane.py --wait 4` → 顶页签 `(326,369)` 切飞机页 → 左列滚到 id 11 →
    点 `(94,1931)` 选泡泡神（`0x3a06 in=1B -> out=1B`，`moveSelect plane=11`）；
    点 `7日体验 (906,1830)` 发 `0x3a31 in=8B -> out=1B`，日志
    `karos plane change role=1 uid=20093 item=20093 plane=11 status=1 valid=1798292237`，
    客户端自动 `0x3a06` 选 11 并收 `push cmd=0x3a33 out=8B`；点
    `永久期限 (906,1687)` 发 `0x3a31`，日志 `uid=20085 item=20085 plane=11 status=1 valid=-1`，
    面板显示 `驾驶中` 且无倒计时/按钮。截图
    `artifacts/b4tail_sel11_ui_20261219.png`、`b4tail_scrolled_target_20261219.png`、
    `b4tail_7d_unlock_20261219.png`、`b4tail_perm_unlock_20261219.png`；
    验收后停服清 WAL 并恢复 `/tmp/pkq_b4tail_before.db`，重启后 schema 自动迁移到 v41。
  - **B4 尾 2（2026-12-19，schema v42）**：`0x5b05 cs_plane_equip → 0x5b06`（成功
    `u8 0 + u16 planeID + u16 slot + u64 itemUID`；请求第 4 个 `u16 oldPlaneID` 为客户端
    实际发送，已补 `protocol.yaml`）、`0x5b07 cs_plane_down_equip → 0x5b08 {u8 status}`
    （`u16 planeID, u16 slot`）、`0x5b0b cs_plane_equip_info → 0x5b0c`
    （`u16 n + n×{u16 planeID,u16 slots, slots×{u8 slot,u8 state,u64 itemUID}}`，2202B）、
    `0x5b0d cs_plane_equip_compose_batch → 0x5b0e {u8 status}`（mode 0 单个/`u8 mode +
    u64 itemUID`；0 成功/2 金币不足/3 非法/4 数量不足）。解析 `xml/airport_nature`（55 行）、
    `plane_equip_sign`（50 行 6..55）、`plane_equip_combine`（24 行）；道具 Type 105，
    槽 1..4 持久化到新表 `plane_equip(role_id,plane_id,slot,item_id)`（v41→v42 幂等迁移 +
    `LoadKaros`/`SaveKaros`）。**客户端保护**：槽位只对 `plane_equip_sign` 有行的模板
    6..55 下发/接受，否则 `PM_NodePlaneEquipUnit::setData` 会把缺失的 `plane_icon` 交给
    `createSpriteFrame` 导致空指针 SIGSEGV（真机复现于 plane 2，已用签名表守卫消除）。
    断言：`vertical_slice` B4 tail 2（info 55→50 模板、equip/move/幂等/坏槽/坏道具/撤销
    plane<6、已装备不可合成、down、mode0 合成、mode1 双组、重复合成、重连保留、贫穷
    status 2）→ **310 ×2**；`persistence_check` phase 51c（equip + compose 后 SIGKILL 保持
    + v38→v42 迁移）→ **209**；build / `--self-test` / ctest 1/1 全绿。真机原
    `PM_LayerUnionPlaneSign`（临时 seed plane_level=6）点槽位开原 `PM_LayerPlaneEquipList`，
    点装备发 `0x5b05 in=14B -> out=13B` + `pre-push 0x5b0c`，槽位绘制道具图标；点卸下发
    `0x5b07 in=4B -> out=13B`；点单次合成发 `0x5b0d in=9B -> out=1B`（扣 500,000 金币、
    5 个 23202 → 23302）；截图 `artifacts/b4tail2_*_20261219.png`。MVP 道具按 itemID 堆叠
    为单个 ItemData，原 UI 的“闲置数量/最大消耗”按 ItemData 行数计为 1/0，故原面板
    “批量合成”按钮不发包（mode 1 由协议断言覆盖，非入口不可达）。验收后已恢复设备库
    `/tmp/pkq_planetest_before.db` 并迁移到 v42，终态 role1 `gold=48236974/diamond=12780/
    energy=180/coin_buy_times=2`、`plane_level=2`、`plane_equip` 空、无临时 Type105 道具。
  - **B4 尾 3（2026-12-20，schema v43）**：
    - 技能冷却持久化：`KarosState::plane_skill_cd` 按 `skill_id` 键存 unix 秒截止，
      schema v42→v43 新建 `plane_skill_cd(role_id, skill_id, use_time, PRIMARY KEY(
      role_id, skill_id))`；`KarosSkillRows` 清理过期项并标 dirty，`OnKarosUsePlaneSkill`
      成功后立即 `SaveRole`，`PushKarosSelf`/`OnKarosSelf` 读写真实冷却。`persistence_check`
      phase 51d 断言 0x3a08 → 再次请求 status 4 → SIGKILL 重启后 `0x39e5` 仍带同一
      use_time 且再请求 status 4。
    - 战场剩余 7 命令：`0x39ed→0x39ee`（4×u16 0，8B）、`0x39ef→0x39f0`（status 2 不可用）、
      `0x39f6→0x39fb`（`cs_carlos_talk` 的 `SerBuffer::Write` 字符串是 `u16 长度+文本`；
      内存 ring 50 行，回显并广播；`ResponseCommandFor` 显式映射）、`0x39f7→0x39f8`
      （`u16 n + n×PM_Carlos_Talk`）、`0x39f9→0x39fa`（`u16 n + n×PM_Carlos_Rank_Dtl`，
      前 20 + 自己，serverID=1）、`0x39fd→0x39fe`（报名 1/否则 0）、`0x3a04→0x3a05`
      （`u8 1 + u32` 本季末 `KarosSeasonEndUnix`）。`--self-test` 7 条映射断言。
    - Type-105 拆行 + 全量刷新：`WriteItemBag` 对 Type-105 按份输出 1-count 行（0 号
      uid==itemID，其余 `PlaneCopyUid = 0x100000000|item_id<<16|i`，上限 500），
      `ResolvePlaneItemUid` 还原 itemID；`PushItems`/`PushItemCounts` 遇 Type-105 降级为
      `PushBagRefresh`（`0x2984`）；合成成功 `pre_push` 一帧 `0x2984`、不发 `0x2976`。
      原 `PM_LayerPlaneEquipList` 的闲置/最大计数与“批量合成”按钮因此可用。
    - 断言：`vertical_slice` 新增 B4 tail 3 一条 + tail 2 `split_rows`/`comp0_refresh`，
      两个 fresh DB 各 **311**；`persistence_check` `SCHEMA_VERSION=43` + phase 51d +
      v38→v43 迁移断言，总计 **210**；build / `--self-test` / ctest 1/1 全绿。
    - arm64 真机（1080×2340，`M5 PASS (error get=0)`，无 SIGSEGV，无 Frida 伪造回包/
      删节点）：Type-105 列表显示 `能量防御盾.Lv2 / 闲置数量:5 / 最大消耗:500.00千`，
      批量合成 `(962,2149)` → `0x5b0d in=9B -> out=1B`（`mode=1 groups=1 cost=500000
      status=0`）、单帧 `pre-push 0x2984 out=1754B`，DB 23302=1、金币 47736974，面板变
      Lv3；卡洛斯顶页签 `(354,362)` → 进战场 `(540,1950)` → 聊天 `(1045,1899)` →
      输入框 `(440,2093)` 输入 `tail3hi` → `keyevent 66` 提交 → 发送 `(931,2093)`：
      `0x39f6 in=9B -> out=24B`、`karos talk role=1 len=7 rows=1`，行显示
      `vsh11106：*ai*3hi`；战绩页签 `(295,352)` → `0x39f9 in=0B -> out=29B` 表格显示
      `vsh11106 [1区-1] 40 0 0 1143`；回战场点飞机 `(202,1331)` 再点查看 `(88,1330)` →
      `0x39ed in=8B -> out=8B` 打开 `PM_LayerKarosPlayerReport`；技能冷却在停服重启
      客户端后读回，冷却期内客户端不再发 `0x3a08`，到期后再点 `(994,1786)` 发
      `status=0 useTime=1797698010`。`0x39ef` 仅 `TK_SceneGame::rePlay` 调用、`0x39fd`
      按钮在 `rebornSec=0` 时常活隐藏，二者由协议断言覆盖并记明原因。截图
      `artifacts/b4tail3_*_20261219.png`（拆行/批量）与 `artifacts/b4tail3_*_20261220.png`
      （卡洛斯签到/聊天/战绩/载具详情）；坐标写入 `tools/coords.json`。验收后停服清
      WAL 并从 `/tmp/pkq_b4tail3_before.db` 恢复，重启迁移到 v43。
  - 未做（不阻塞本项闭环）：`airport_nature` 表数值全 0，仅解析未参与属性计算；
    `plane_equip_sign` 仅用于客户端图标与槽位保护。
- [x] **B5 转生真实规则**（2026-12-19，schema 仍 v40）：
  - 规则：`role_rank 0→1` 时 `level=1`、`exp=0`、等级上限 **300→600**
    （`RoleLevelCapForRank` = 300 + 300×rank，夹到客户端 `role_level_exp` 600 级硬顶；
    `Role::AddExp` 按角色 `LevelCap()` 封顶，精灵 `AddGerExp` 仍 50 级）；
    `cs_version 0x300E` 的 `u16 maxLevel` 登录前 300、登录后按角色实际上限（rank1=600）。
    成功时分两步 pre-push 即时刷新客户端缓存：`0x277C sc_role_update_exp {u64 0}`
    与 `0x277B sc_role_update_level {u16 1}`（先 exp 后 level，都在 `0x27B6` 之前）。
  - 同步证据（原 UI，无 Frida 伪造回包/删节点）：主城顶栏 `等级 300 / 99%`
    （`artifacts/b5_role_panel_before_20261219.png`）→ 原入口
    `队伍(94,2119)` → 训练师头像 `(81,272)` → `转生(287,1167)` → 条件面板显示
    `角色等级达到300级 (300/300)` 三行全勾（`artifacts/b5_trainer_rank_before_20261219.png`）
    → 点 `转生(540,1737)` 发 `0x27b5 -> 0x27b6`，日志
    `role do_transmigration role=1 rank 0 -> 1 level 300 -> 1 cap=600` +
    `pre-push 0x277c/0x277b`；回主城顶栏当场变 `等级 1 / 0%`
    （`artifacts/b5_after_transmigration_20261219.png`），个人信息 `等级:1 / 经验:0/10`
    （`artifacts/b5_role_info_after_20261219.png`），精灵成长面板队伍槽回到
    20/40/60 级锁定态（`artifacts/b5_growth_panel_after_20261219.png`）；道馆第 11
    「烟墨道馆」仍「挑战」、第 12 绿岭锁（`artifacts/b5_dojang_ch11_20261219.png`）；
    服务端重启 + 客户端冷启动后 rank1/level1/exp0/`maxLevel=600` 保持
    （`artifacts/b5_role_panel_after_restart_20261219.png`），无 SIGSEGV。
  - 断言：`vertical_slice` **304 ×2**（`cs_version` 300/300 与 needLevel=300，
    登录后 cs_version 仍 300），`persistence_check` phase 34（等级 300 转生、
    pre-push 0x277B/0x277C 载荷、`cs_version` 600、SIGKILL 后 DB/wire 保持）+
    phase 52（真实扫荡经验：rank0 299→300 封顶、rank1 599→600 封顶以及 SIGKILL 保持），
    总计 **207**；build / `--self-test` / ctest 1/1 全绿。
  - 实测坐标写入 `tools/coords.json`（`main_city.team/proving`、`formation_main`、
    `trainer_equip_panel`、`trainer_rank_panel`、`proving_panel`、`dojang_panel`、
    `flow_b5_transmigration`、`flow_b5_dojang`）。
- [x] **B6 概率公示面板**（2026-12-19，schema 仍 v40，只读）：
  - 服务端：`include/pkq/frame.hpp` `ResponseCommandFor` 补非连续映射
    `0x5B69→0x5B6B`（+2）与 `0x5B6C→0x5B6F`（+3），`0x5B70→0x5B71` 仍 +1；
    `world.hpp` 新增三条命令常量与 `OnRateInfo/OnRateClass/OnRateSearch`；
    `world.cpp` 按本服自建模型生成只读表——4 个 class（`扭蛋概率` / `装备礼盒` /
    `精灵蛋` / `其他礼盒`）；扭蛋 6 组按 `BoxStarForDraw` 星级权重发万分比
    （精灵物品抽 3/4/5 星 = 7000/2500/500，钻石抽 4/5 星 = 7500/2500，等）；
    装备礼盒 11..17、训练师礼盒 70..76、Z 纯晶 134..137、钥石 158..161 按同星真实池
    均匀分摊 `10000`（整数余数给前几行；训练师 1/2/3 星按模型放宽到全池）；
    精灵蛋 21..26 每组单行 `100%` 标 `N种等概率`；`21510` 金币箱 `金币*1000 100%`。
    `cs_rate_search` 解析 `{u16 count, u32 ids[], string keyword}` 后原样回显，再按
    关键词（大小写不敏感，匹配组名/行名）或请求 ids 过滤所有 class 的组。
  - 断言：`src/main.cpp --self-test` 新增三条 `ResponseCommandFor` 映射断言；
    `tools/vertical_slice.py` 新增 B6 4 条（4 类名与扭蛋精确权重、礼盒池行/万分比求和
    10000 与金币箱、搜索 `"1"`/无命中/按 id 过滤与未知 class 回空、只读快照不变）→
    总计 **308 ×2**（两个 fresh DB）；`persistence_check` 保持 **207**；
    build / `--self-test` / ctest 1/1 全绿。
  - 真机（arm64 原 UI，无 Frida 伪造回包/删节点）：主城快速入口翻页 `(1012,1938)`
    → 概率查询 `(890,1938)` 进入原 `PM_LayerRateMain`「道具概率查询」，日志
    `rate info classes=4`、`0x5b69 in=0B -> out=59B`，自动请求首类
    `rate class id=1 groups=6 rows=21`、`0x5b6c in=1B -> out=789B`；面板显示
    `5星精灵 5% / 4星精灵 25% / 3星精灵 70%`；点 `装备礼盒` `(155,410)` 收
    `id=2 groups=7 rows=132`，显示 `1星装备箱` 18 行 `5.55/5.56%`；点 `其他礼盒`
    `(154,598)` 收 `id=4 groups=16 rows=461`，显示 `五星训练师装备箱` 23 行
    `4.34/4.35%`。搜索：点输入框 `(395,2000)` + `adb shell input text 1`，原
    `CCEditBox` 起原生浮层，点 IME 勾 `(1004,2141)` 提交后在底部输入框显示 `1`，
    点 `查询` `(885,1990)` 发 `0x5b70 in=29B`（`ids=6 keyword="1"`）收
    `0x5b71 out=404B`，出现「搜索结果」类 4 组/21 行
    （`1星装备箱` / `2星精灵蛋` / `6星精灵蛋` / `金币*1000`）；面板全程无 SIGSEGV。
  - 截图：`artifacts/b6_entrance_20261219.png`、`b6_rate_panel_20261219.png`、
    `b6_rate_equip_20261219.png`、`b6_rate_other_20261219.png`、
    `b6_rate_search_20261219.png`；实测坐标写入 `tools/coords.json`
    （`main_city.quick_page_toggle/rate_entrance`、`rate_panel`、`flow_b6_rate`）。
- [x] **B8 成长主线任务（M16 切片 6，2026-12-20，schema v44）**：
  `cs_maintask_info 0x4011`（空）→ `sc_maintask_info 0x4012` = `{u32 taskID, u64 finish,
  u8 state}`（只下发 `xml/maintasks` 331 行的当前未领行，state 0 进行中/1 可领取）；
  `cs_maintask_draw 0x4013 {u32 taskID}` → `sc_maintask_draw 0x4014` = `{u8 status[, 1:
  u16 n + n×p_rewardValue]}`，状态码 1 成功/2 任务不存在/3 已领取/4 未完成/5 未开启；
  `ResponseCommandFor` 显式 `0x4011→0x4012`/`0x4013→0x4014`；新表 `maintask_claim`
  （v43→v44 + phase 53 + v38→v44 迁移断言），成功领取发奖后 `SaveRole` 并推下一行 `0x4012`。
  条件按 `desc` 前缀覆盖全部 331 行（等级/转生/普通关 page1/转生后关 page4 number=100+N/
  上阵只数/首只精灵等级/战力/`funtype=804` 家园建筑）；精灵进化+转生与装备强化/精炼
  4 类无法观测保持 0。断言：`vertical_slice` **312 ×2**，`persistence_check` **212**，
  `--self-test` 2 条映射。arm64 原 UI 验收（无 Frida 伪造/删节点；临时把 role1 等级置 5，
  验后从 `/tmp/pkq_p1_pre_ui.db` 恢复）：主城 `任务 (829,466)` 默认开 `主线任务` 页，
  `0x4011 in=0B -> out=13B`，卡片「训练师等级达到2级 / 1/1 / 完成 / 500.00千 / 600 / 600」，
  点 `领取奖励 (541,1750)` 发 `0x4013 in=4B -> out=18B` + `push 0x4012 out=13B`，
  顶栏金币 `48.23→48.73百万`、飘 `获得金币*500000 / 木材*600 / 石头*600`，卡片当场
  切到 1002（4.00百万/400/400）；连领 1002/1003 后顶栏 `53.73百万`，卡片切到 1004
  「上阵2只精灵 1/2」且按钮变 `前往`；DB `maintask_claim=[1001,1002,1003]`，无 SIGSEGV。
  截图 `artifacts/m16_maintask_before_20261220.png`、`m16_maintask_claimed_1001_20261220.png`、
  `m16_maintask_claimed_1002_20261220.png`、`m16_maintask_next_1004_20261220.png`；
  坐标 `tools/coords.json` → `task_panel.tab_main [298,527]`、`claim_or_go [541,1750]`。
- [x] **B9 龙穴切片 5 飞行/暂停/聊天（M23，2026-12-20，schema 仍 v44）**：
  `cs_carlos_relic_mov 0x3a14 {u32 targID} -> 0x3a15 u8 status`（0 成功/2 不可前往）、
  `cs_carlos_relic_mov_stop 0x3a16 -> 0x3a17` 空回包 + 0x3a2f 推送、
  `cs_carlos_relic_talk 0x3a2b {u16 len + bytes} -> 0x3a2e 单行 PM_Carlos_Talk`、
  `cs_carlos_relic_get_talk 0x3a2c -> 0x3a2d u16 n + n 行`；`ResponseCommandFor` 显式
  `0x3a14→0x3a15`、`0x3a16→0x3a17`、`0x3a2b→0x3a2e`、`0x3a2c→0x3a2d` + `--self-test`
  4 条。岛屿坐标服务端统一给（1..5 + 6 大 boss，×10 上线，出生点 300,420），
  0x3a12/0x3a13/0x3a2f 复用 `PM_Carlos_Player` 行；战场结束时间改滚动 2400 秒
  （`DragonWarEnd`）以落在客户端 `endTime-serverTime < 0x961` 的激活窗口内；0x3a12
  进图自动置 `sign=1` 落库。修复两个空回包崩溃：0x3a29 回 31B（u32 targID +
  25B island part + u16 0 玩家）、0x3a25 回 5B（u16 0 精灵 + u8 0 附魔 + u16 0 排位）。
  断言：`vertical_slice` **317 ×2**，`persistence_check` **212**，`--self-test` + ctest 1/1；
  arm64 原 UI 验收（无 Frida 伪造/删节点）：进图日志 `dragon enter auto-sign role=1`、
  `pre-push 0x3a12 out=253B`；双击岛5 飞过去 → `0x3a29 out=31B` 打开快龙战斗层无 SIGSEGV；
  飞行中点飞机弹出 `查看/暂停`，点暂停发 `0x3a16`、落点停在 `(382,808)` 且不触发到达；
  聊天输入 `hello` + keyevent 66 + 发送 → `0x3a2b in=7B -> out=22B` 行显示，全程无
  `Fatal signal/SIGSEGV`。截图 `artifacts/m23_dragon_*_20261220.png`，坐标入
  `tools/coords.json` 的 `dragon_map` / `dragon_chat`；验收后已从
  `/tmp/pkq_p2_pre_ui.db` 恢复设备库并重启 12381（pid 88274，schema v44，md5
  `b8987fbb482fe3db16c6db3c5a2f4202`；`libgame_fix28.so` md5 未变）。
- [x] **M27 legacy 旧版扭蛋 4 命令**（2026-12-20 协议级 + 持久化断言，**无 arm64 原 UI**）：
  `cs_box_shop_view 0x2EF6` / `cs_box_shop_refresh 0x2EF8` / `cs_box_shop_get 0x2EFA` /
  `cs_box_free_get 0x2EFC` 与 `ResponseCommandFor` 4 条（+1）落地；offer 预生成计数
  复用 `role_daily` keys 17..25，免费复用 keys 9/11/13，无 schema 变更（仍 v44）。
  原 `PM_LayerCardBoxShop::create`（0x13e1a78）与 `PM_LayerCallShopNewMain::create`
  （0x13c65b0）无调用者，主城扭蛋走 `PM_LayerNewEgg`，故原 UI 不可达；不做 Frida 伪造，
  用协议/持久化断言覆盖（`M27_GACHA.md` §7）。断言：`vertical_slice` **323 ×2**、
  `persistence_check` **213**（phase 54）、`--self-test` 新增 4 条。
- [x] **M15 新签到切片 4 老虎机/抽奖池/筹码兑换**（2026-12-20 协议级 + 持久化断言，
  **无 arm64 原 UI**）：`cs_dSign_draw 0x4212` / `cs_dSign_laohuji 0x4214` /
  `cs_dSign_convert_chip 0x4216` + `0x4206 info` 四槽回填；`xml/sign_lottery`
  6 级奖池解析；新表 `dsign_lottery` v44→v45；`PM_LayerDailyRewardPool` 无
  `create()` 调用者（死 UI），0x4212 只做协议断言；老虎机/兑换本轮未跑 arm64
  原 UI（`M15_DSIGN.md` §9）。断言：`vertical_slice` **330 ×2**、
  `persistence_check` **218**（phase 55）、`--self-test` 新增 3 条。
- [x] **M27 切片 8 传奇扭蛋 / 点券商城**（2026-12-20 协议级 + 持久化断言，
  **无 arm64 原 UI**）：`cs_box_ticket_info 0x2F00→0x2F01`（u16 280/2800）与
  `cs_box_ticket_shop 0x2EFE→0x2EFF`（u8 mode：1 单抽/2 十连，扣点券后发
  `xml/item/showGer` 33 只精灵，回 `u8 1 + u16 n + n×{u8 7, u32 type_id<<16|1}`，
  拒绝 `u8 2`）；成功前 pre-push `0x27B3` 余额与 `0x28EA` 新精灵；新列
  `role.ticket` v45→v46；`ResponseCommandFor` 2 条 + `--self-test` 2 条；
  `protocol.yaml` 0x2EFE 参数改 `unsigned char`；`PM_TicketInterface`/802 有正常
  create 链但本轮未跑 arm64（`M27_GACHA.md` §8）。断言：`vertical_slice`
  **331 ×2**、`persistence_check` **220**（phase 56）。
- [x] **M15 旧签到 113（`PM_DailyRewardDataManager`）**（2026-12-20 协议级 + 持久化断言，
  **2026-12-21 arm64 原 UI 页签+签到通过**）：`cs_sign_reward_info 0x50DD→0x50DE`、
  `cs_sign_reward 0x50E0→0x50E1`（type1 顺序签一天一次、type2 累计档位 5/10/15/20/25/30），新表
  `legacy_sign` / `legacy_sign_sum` v46→v47，`ResponseCommandFor` 2 条 + `--self-test`
  2 条（`M15_LEGACY_SIGN.md`）；原 113 入口 `PM_DailyRewardMainLayer` 实测月签/0x50E1
  弹窗刷新通过（见下方 B7 记录）；断言：`vertical_slice` **332 ×2**、
  `persistence_check` **223**（phase 57）。
- [x] **109 商店补齐（`TK_ShopManager`/`PM_ChargeInterface`，schema v48）**
  （2026-12-20 协议级 + 持久化断言，2026-12-21 arm64 原 UI 主要操作通过）：
  `cs_shop_encounter 0x29D6/0x29D7`、`cs_shop_refresh 0x29E0/0x29E1`（6666 扣 50 钻 /
  50000 扣 50 公会货币）、`cs_shop_seed 0x29E7/0x29E8`（6676 五行种子）、
  `cs_shop_set_pay_type 0x29EC/0x29ED`、`cs_shop_family_limit_info 0x29E2/0x29E3`、
  `cs_shop_family_lilmit_buy 0x29E4/0x29E5`、`cs_role_newLimit_all 0x2657/0x2658`、
  `cs_activity_get_payExt_info 0x2EBC→0x2793`；`Catalog::ShopGoodsOfShop` 合成商店
  6666/50000（37/725 行）；`Role` 五钱包 + `shop_refresh`/`shop_limit_use` 表 v47→v48；
  2026-12-21 真机确认商店面板、`PM_UnionShop` 与 `TK_ShopMystery` 刷新、
  `PM_LayerHomeShop` 种子列表（5 行）与 `TK_ShopMain`/`PM_ShopPay` 支付页刷新；
  `cs_shop_family_limit_*` 在 readable 无调用点（仅协议/持久化断言），`0x29EC` 未点
  支付按钮；断言：`vertical_slice` **343 ×2**、`persistence_check`
  **225**（phase 58，`M28_SHOP_FULL.md`）。
- [x] **115 分解炉（`ItemManager` 五条命令，schema 仍 v48）**（2026-12-20 协议级 +
  持久化断言，2026-12-21 arm64 原 UI 提交通过）：`cs_item_decompose 0x2994→0x2995`（kind 1
  精灵/2 装备/3 符文/4 训练师装备/5 特性书，最多 10 件炉内材料）、
  `cs_item_decompose_again 0x2999→0x299A`（扣 1 还原药剂，缺药返 5）、
  `cs_item_decompose_by_money 0x2997→0x2998`（扣 30 钻石，不耗药）、
  `cs_item_decompose_by_money_cost 0x299B→0x299C`（30）、
  `cs_item_decompose_again_cost 0x299D→0x299E`（1×还原药剂）；解析
  `xml/item/equip_decompose`、`equip_dec_grade`、`decompose_book`；奖励模板行
  type3 徽章/type6 打包物品，奥义结晶走 `Role::resolve_coin` + push 0x27D8；
  2026-12-21 原 UI 已确认材料环/选择面板、`onMultiBuyClick` 发送、奖励弹窗与
  `resolveCost` 成本查询（`0x299B/0x299D`）；断言：`vertical_slice` **350 ×2**、
  `persistence_check` **229**（phase 59，`M29_DECOMPOSE.md`）。
- [x] **103 合成炉（`PM_ComposeInterface`/`PM_ComposeMgr` 九条命令，schema 仍 v48）**
  （2026-12-20 协议级 + 持久化断言，2026-12-21/22 原 UI 全部子面板通过）：
  `cs_combine_do 0x3391→0x3392` + 推送 `0x3393/0x3394`、`cs_combine_info 0x3397→0x3398`、
  `cs_combine_mega_info 0x3399→0x339A`（20 行 + 基础精灵行）、`cs_combine_do_mega 0x339C→0x339D`、
  `cs_combine_decompose_birds 0x339E→0x339F`（47150→22057 / 38060→22058）、
  `cs_combine_evolution 0x33A0→0x33A1`（只列 38060）、`cs_ger_mirror_info 0x28EF→0x28F0`、
  `cs_ger_mirror_convert 0x28F1→0x28F2`、`cs_ger_mirror_commit 0x28F3→0x28F4`；kind 1..9
  （模板/随机/批量随机/升星石/训练师 Z/阵型/超精灵/涅槃），其中 kind3 新增 72 专场
  `PlanRandom72`，升星石按 family 混 type id 随机下一星，镜像按模板星级且保留质量；
  解析 `xml/item/combine`、`RandomCombine`、`megaGer`、`xml/mirror`、`zequip_trainer_compose`、
  `xml/alpha_ger_equip/alphager_compose`、`xml/supergeneral`；随机类别 1..7 按客户端
  item/精灵池；镜像 500/1000/2000 钻石，pending 仅进程内；`SaveGers` 更新持久化
  `type_id`，移除精灵后推 `0x28AC` 全量队伍。原 UI 已确认 `PM_LayerComposeMain`/
  `PM_LayerMirrorMain`/`PM_LayerAlphaGerCompose`/`PM_LayerStoneCompose`/
  `PM_RandomComposePlatformEx`/`PM_NirvanaRoleMainLayer`/`PM_LayerFormationEquipLevelup`/
  `PM_LayerTrainerZEquipLevelUp` 提交、扣费/奖励、并落库；断言：`vertical_slice` **418 ×2**、
  `persistence_check` **266**（phase 60，`M30_COMBINE.md`）。
- [x] **404 膜拜钻石兽（`TK_LayerUnionOrz`/`TK_UnionManager`，schema v49）**
  （2026-12-20 协议级 + 持久化断言，2026-12-21 arm64 原 UI 任务卡/刷新/挑战/领奖通过）：
  `cs_family_worship 0x343A→0x343B`（`u8 type` → `u8 type,u8 result[,u32 taskId]`）、
  `cs_family_worship_fight 0x343C→0x343D`（成功 `status + u16 + WriteStructDatas + u32 reward`）、
  `cs_family_worship_info 0x343E→0x343F`、`cs_family_worship_limit 0x3443→0x3444`；
  推送 `0x3440/0x3441/0x3442` 与 `0x4E8C`；膜拜 `type1`（个人 3/公会 10/奖池每次 +5）/
  刷新 `type2`（1000 金币，可替换激活任务并 pre-push 旧行移除）；`xml/task` type6
  条件 `800/801/802/803` 与 17 个任务、`64001` 挑战 7020 钻石兽（奖励暂存、领取
  扣池）；`role` 四列 + `guild` 三列 v48→v49。原 UI 真机确认 `TK_NodeUnionOrz`/
  `TK_LayerUnionOrz`（`gui_union_orz.ccbi`）面板、占卜、任务卡、刷新替换、挑战战斗、
  跳过/结算、领取奖励与扣池；刷新回归补齐 `vertical_slice` **415 ×2**、
  `persistence_check` **264**（phase 61/76，`M31_WORSHIP.md`）。
- [x] **110 联系GM（`PM_FeedBackInterface`，schema v50）**
  （2026-12-20 协议级 + 持久化断言，**2026-12-22 arm64 原 UI 不可达记录**）：
  `cs_role_suggest_open 0x2794→0x2795 {u8 open}`（固定 1，客户端存
  `PM_FeedBackInterface+0x21` 供 `allowShow()` 显示入口）、`cs_role_suggest
  0x2796 {string title, string content}→0x2797 {u8 status}`（0 受理 / 1 拒绝）；
  无角色/空串/截断与同角色 600 秒冷却均回 1，受理写 `feedback` 表并回 0。
  原 UI 验证（角色信息 + 聊天）：角色信息可正常打开/切页/关闭但无可见 GM 入口；
  CCB `gui_main_role_information.ccbi` 有 `onConnectGM`/`new_btn_gm01.png`，Frida 读到
  回调 `fn=0x16d18a8` 的 `CCMenuItemImage`（world tap=(915,1025)，enabled=1），
  但其上层 `CMenu` 的父 `CCNode` `visible=0`；同坐标重叠的 ThemeBoss 菜单
  （`fn=0x16d2104`，tap=(904,995)）接收点击并只发 `0x4859`。新聊天
  `PM_LayerRoomChatMain`（`gui_main_new_chat.ccbi`）无 GM/反馈 tab（仅世界/本服/
  系统/公会等 + 两个「禁言」）；旧 `TK_LayerChatList` 仍挂在屏外 (1552,771)。
  日志 `0x2794/0x2795/0x2796/0x2797` 与 `feedback` 写入均为 0；不绕过入口/不伪造面板，
  结论记为不可达。截图 `artifacts/b7_20261221/m32_feedback_role_info_no_entry_20261222.jpg`
  与 `m32_feedback_chat_tabs_no_gm_20261222.jpg`；断言：`vertical_slice` **418 ×2**、
  `persistence_check` **266**（phase 62，`M32_FEEDBACK.md`）。
- [x] **家园收尾 7 条（`PM_HomeLandManager`，schema v51）**
  （2026-12-21/22 原 UI 子集 + 不可达记录）：
  `cs_home_up_stage 0x5145→0x5146`、`cs_home_task_info 0x514B→0x514C`、
  `cs_home_task_operate 0x514D→0x514E`、`cs_home_bounty_task_info 0x5150→0x5151`、
  `cs_home_cirrus_info 0x5152→0x5153`、`cs_home_cirrus_fight 0x5154→0x5155`、
  `cs_home_cirrus_operate 0x5156→0x5157`、`cs_home_exchange 0x5159→0x515A`；
  原 UI 已通过任务大厅/悬赏/魔藤生产/领奖/积分兑换与 `0x514D` 状态机流程；
  `cs_home_up_stage 0x5145` **原 UI 不可达**：唯一调用点
  `PM_LayerHomeLandBook::onLevelUpClick`，面板仅由
  `PM_LayerHomeMainStruct::onWorkBookClick` 打开，而 struct 只在
  `PM_LayerHomeLandBook::onCloseClick` / `toGoHome` 创建；`PM_LayerHome::initFunctions`
  无 401 绑定，主城 `PM_LayerHome` UI 树实测无 401/家园节点（仅种植园建筑），
  截图 `artifacts/b7_20261221/m33_up_stage_main_city_20261222.jpg`。
  断言：`vertical_slice` **418 ×2**、`persistence_check` **266**
  （phase 63 重写，`M33_HOME_TASK_CIRRUS.md`）。
- [x] **114 成就（`xml/task` type 3，复用任务协议，无 schema 变更）**
  （2026-12-20 协议级 + 持久化断言，**2026-12-21 arm64 原 UI 页签+领取通过**）：
  复用 `cs_task_get_info 0x4E87` / `cs_task_operate 0x4E89`（无新增命令），补齐
  `2001` 战力 / `2002` 竞技场历史最高名次 / `2005` 同时出战（单首发如实 1）/
  `2202/2203` 世界首领晚/午伤害排名条件，`104/300/2012` 既有；`409/2201/2207/2208/
  2224/2225` 无模型保持 `(2,0)`；`0x4E8C` 新增 type 3 行且按连接去重（只在 2→3 推一次，
  首次 `0x4E87` 重建集合）避免成就完成弹窗重复播放；原 101 任务面板成就页签
  已确认行显示/进度/可领取状态与领取（清章后完成弹窗去重由协议断言覆盖）。断言：
  `vertical_slice` **393 ×2**、`persistence_check` **245**（phase 31/64，
  `M34_ACHIEVEMENT.md`）。
- [x] **查看他人信息 / 角色对比面板（`TK_TeamData` + `PM_SpriteKingInterface`，M35）**
  （2026-12-20 协议级 + 持久化断言，**2026-12-21 arm64 原 UI 对比面板通过**）：
  `cs_ger_view_other 0x28B3→0x28B4`、`cs_ger_view_other_dtl 0x28CA→0x28CB`、
  `cs_team_view_other 0x34D7→0x34D8`、`cs_team_view_other_dtl 0x34D9→0x34DA`；
  复用 `ResolveHomeRole` 离线读取目标角色、`WriteGerSnapshot` 写最多 8 槽精灵；
  详情 `PM_RoleCompareDataMgr::Read` 的训练师装备/阵型/伙伴/晶体/在线属性区块
  暂以 0 行下发。已从好友列表真实入口打开阵型对比/角色详情，确认名称/等级/战力/
  精灵行/空区块渲染与返回不 SIGSEGV（见下方 B7 记录）。
  断言：`vertical_slice` **395 ×2**、`persistence_check` **248**（phase 65，
  `M35_VIEW_OTHER.md`）。
- [ ] **B7 其他新面板/新协议**：以后每个新玩法按“协议断言 + 一次 arm64 原 UI 验收”走，
  不要只交协议测试就宣称闭环。

### B7 arm64 原 UI 验收记录（2026-12-21，fix28 + `/tmp/pkq_b7.db`）

验证环境：AVD `pkq`（arm64，无 houdini），`build/libgame_fix28.so`，`tools/m5_launch.sh`
冷启动 M5 PASS（`TK_SceneMain::init loading time`，`error get=0`）；测试库为
`data/pkq.db` 副本，role 1 `vsh11106` 置 level=120、pvp_used=0，并额外插入 guild 1
成员 `guest_3`（role 2）以打开好友/公会入口。截图见 `artifacts/b7_20261221/`。

- **M35 查看他人信息（完整通过）**：主城 → 组队/好友按钮 → 好友列表 `guest_3`
  头像 →「阵型对比」发送 `0x28B3 in=7B -> out=121B`（服务端日志
  `ger view other role=1 target=2 found=1 gers=1`），`TK_SceneTeamCompare`
  显示 `guest_3 等级:50 战力1.51千` / `vsh11106 等级:120 战力2.23千` 及各自
  1 只首发精灵；点敌方训练师/精灵发送 `0x28CA in=7B -> out=147B`（
  `ger view other dtl ... found=1 gers=1`），`PM_LayerRoleCompare` 显示
  妙蛙种子 +5、战力 1.51千、攻击 263/生命 988/速度 38/资质 0.28 与技能/装备
  区块，返回两层面板均正常、无 SIGSEGV。截图
  `m35_team_compare_20261221.jpg`、`m35_role_compare_20261221.jpg`。
- **114 成就（原 UI 页签+领取通过）**：主城任务 → 个人成就页签显示
  `战无不胜5/3/2/1、决斗高手1...` 行与领取按钮；点 `战无不胜5` 发送
  `0x4E89 op=2 task=20089 type=3`，回 `0x4E88` 并推 `0x277D/0x277F/0x27C3`
  （`claim value=1 rewards=1 diamond=500`），按钮变「已领取」；截图
  `m34_achievement_list_20261221.jpg`、`m34_achievement_claimed_20261221.jpg`。
  清章后完成弹窗单次去重本轮未重建章节，仍由 `vertical_slice`/`persistence_check`
  覆盖协议侧。
- **M15 旧签到 113（原 UI 页签+签到通过）**：主城「每日签到」打开
  `PM_DailyRewardMainLayer` 月签 30 天格 + 累计进度 `0/31`；点第 1 天发送
  `0x50E0 in=2B -> out=10B`，服务端 `sign reward type=1 sign=1 ...
  coin=50000000 ... signed=1`，并推 `0x277D/0x277F/0x27C3`，界面刷新；
  截图 `m15_old_sign_20261221.jpg`、`m15_old_sign_claimed_20261221.jpg`。
  累计档位宝箱（5/10/15/20/25/30）可见但本轮未逐个领取。
- **新签到 818（附加验证）**：主城「签到」发 `0x4206 -> out=57B` 打开
  2026-12 月历（累计签到 8 天），点 21 日发 `0x4208 -> out=12B`，服务端
  `dsign role=1 day=20261221 ... items=1 streak-total=9`，推
  `0x2975/0x277D/0x277F/0x27C3` 并刷新；截图 `m818_new_sign_*.jpg`。
- **404 膜拜钻石兽（原 UI 占卜/任务卡/刷新/挑战/领奖通过）**：公会 → 钻石神殿
  （公会大厅顶部 `(853,388)`）显示总次数/跨天池/可占卜次数；首次占卜发
  `0x343A in=1B -> out=6B`（`type=1 ok task=61001 personal=1 guildTimes=1 pool=5`），
  推 `0x4E8C`×2 + `0x3442/3441/3440`，界面变 1/10、2/3、X5；截图
  `m31_worship_20261221.jpg`、`m31_worship_after_20261221.jpg`。
  2026-12-21 副本 `/tmp/pkq_b7_m31ui.db`（role1 `gold` 金币 98236974、diamond
  20000、激活 61001/seq16；guild pool 10000）：原刷新按钮只画在任务卡上而旧
  `type2` 见激活任务即回 6，修正后点「刷新」实发 `0x343A in=1B -> 0x343B out=6B`，
  日志 `family worship role=1 type=2 ok task=64001 from=61001 gold=98235974`，
  pre-push `0x4E8C` 移除旧行 + 推 `0x277D/0x277F/0x27C3/0x4E8C` 新行，任务卡变为
  「以武会友」（目标挑战钻石兽、奖励 *0、0/1）；点「开始挑战」实收
  `0x343C in=0B -> 0x343D out=238B`（`family worship fight ... task=64001 seed=...
  win=0 damage=487 reward=4 pool=10000`，推 `0x3441/0x4E8C`），战斗界面帝牙卢卡
  对妙蛙种子，点「跳过」进入结算（伤害 487、100%）并「确定」返回；重开面板
  卡片显示 `奖励 *4、1/1` 与「领取奖励」，点领取实收
  `0x4E89 in=5B -> 0x4E8A out=13B`（`task operate ... task=64001 type=6 ...
  diamond=4 ... wor=1`，推 `0x4E8C/0x3442/0x3441/0x277D/0x277F/0x27C3`）；DB
  `role.gold=98235974`（刷新扣 1000）、`diamond 20000->20004`、
  `worship_task_id=0, worship_seq=17`，guild `worship_reward 10000->9996`，
  `task(1,64001)=status 4 day=20261221`。截图
  `m31_worship_task_refresh_20261221.jpg`、`m31_worship_fight_20261221.jpg`、
  `m31_worship_claim_ready_20261221.jpg`、`m31_worship_claimed_20261221.jpg`；
  验收后恢复 12381 原服务与 `/tmp/pkq_b7.db`（`[db] schema at version 52 (was 52)`）。
- **109 商店（原 UI 面板 + 双商店刷新 + 种子列表 + 支付页通过）**：
  副本 `/tmp/pkq_b7_m28ui.db`（role1 diamond=20000、union_coin=1000，清
  `shop_refresh`/`shop_limit_use`）。主城公会 `(888,1722)` → 公会大厅 → 公会商店
  `(150,1400)` 打开 `TK_ShopMain`/`PM_UnionShop`（6 类商店/常规/限时打折/1000）；
  切「限时打折」点刷新实收 `0x29e0 in=2B -> 0x29e1 out=1461B`
  （`[world] shop refresh role=1 shop=50000 refresh=1797883348` + 推 `0x2778`），
  DB `union_coin 1000->950`、`shop_refresh(1,50000)=1797883348`，重进显示 950 与
  `05时50分...后刷新`；切「神秘商店」点刷新实收 `0x29e0->0x29e1 out=85B`
  （`shop refresh role=1 shop=6666 refresh=1797883392` + 推 `0x277d/0x277f/0x27c3`），
  DB `diamond 20000->19950`、`shop_refresh(1,6666)=1797883392`，重进显示 19950。
  截图 `m28_shop_union_panel_20261221.jpg`、`m28_union_refresh_20261221.jpg`、
  `m28_mystery_refresh_20261221.jpg`。
- **109 种子列表（原 UI 通过）**：主城右滑 → 种植园 `(469,1399)` 进入家园实收
  `0x29e7 in=0B -> 0x29e8 out=72B`（`[world] shop seed rows=5`）；点左上「商店」
  打开 `PM_LayerHomeShop` 再次实收 `0x29e7->0x29e8 out=72B`，显示魔法金豆/海星紫晶/
  神奇果豆/觉醒矿晶/进阶矿晶 5 行（price=0 与 XML 一致）；截图
  `m28_seed_shop_20261221.jpg`。
- **109 支付页刷新 / 启动限次（原 UI 通过）**：主城顶部充值 `(965,466)` 打开
  `PM_ShopPay`，实收 `0x2ebc in=0B -> out=4B`（响应 0x2793）并二次触发
  `0x4895 in=4B -> 0x4896 out=8B`（`[world] titleboss discount ticket info ...
  rows=0/0`），8 档充值卡与「可用代金券：0」正常；登录加载期自动
  `0x2657 in=0B -> 0x2658 out=2B`；截图 `m28_pay_page_20261221.jpg`。
  未达项：`0x29e2/0x29e4` 在 readable 无 UI 调用点（`PM_UnionShopInfo` 仅 sc 行模型，
  由协议/持久化断言覆盖），`0x29ec` 未点支付按钮。验收后恢复 12381 原服务
  `/tmp/pkq_b7.db`（`[db] schema at version 52 (was 52)`）。
- **115 分解炉（原 UI 提交闭环通过）**：主城横向滑到合成炉 →「分解炉」
  打开 `PM_LayerResolveMain`，进入发 `0x299B→0x299C` / `0x299D→0x299E`
  成本查询；点材料环空槽（540,816）→ 选择面板切「训练师装备」→ 选
  「精灵王的手表」15618（5 星）→ 确定，评分 2000/史诗；点「分解」经高星确认后
  实收 `0x2994 in=11B -> out=26B`，日志 `[world] item decompose role=1 entries=1
  furnace=1 id=1 badge=819 resolve=124 items=1`，推
  `0x2984/0x296D/0x277D/0x277F/0x27C3/0x27D8`；奖励弹窗「徽章*819 /
  奥义结晶*124 / 超级能量源矿*18」，DB 消耗 15618、增 20104×18、徽章
  2220→3039、resolve_coin 0→124；截图
  `artifacts/b7_20261221/m29_decompose_pick_20261221.jpg` /
  `m29_decompose_reward_20261221.jpg`。`again/by_money` 按钮未逐项点击。
- **103 合成炉（原 UI 全部子面板通过，含零金币成本/72专场/协议修复）**：主城横向滑到
  合成炉 → `PM_LayerComposeMain` →「随机合成」；点空槽（540,862）打开
  `PM_LayerGeneralItemList`，切「装备」选 3 星牧神装备并「放入」5 格
  （图腾/黄金之心/山羊角/面具/铁甲），面板显示 `4星 装备+0`、消耗金币 0。
  首轮 `0x3391` 被拒且不改库，定位为服务端把 `RandomCombine` 的合法 0 成本
  当成非法；修复 `PlanRandomCombine` + `Catalog::HasRandomCombineCost` 并补回归
  断言后重启重试：点「合成」实收 `0x3391 in=46B -> out=1B`，日志
  `[world] combine do role=1 kind=2 p2=0 p3=2 n=5 gold=0 gers+0 items+1`，
  推 `0x3394 out=13B`，弹「恭喜主人获得」（兔，品阶+4、等级 0）；DB 消耗
  10314..10318 各 1、新增 20303×1、金币不变。后续补齐并通过：72 专场（`m30_compose_72_*`）、
  批量/全部（`m30_compose_all`）、mega（`m30_compose_mega_*`，基础精灵行修复）、
  mirror（`m30_compose_mirror_*`，模板星级修复）、升星石（`m30_compose_stone_ready`，
  family 混 type 修复）、阵型/训练师 Z（`m30_compose_kind7_*`/`trainerz_*`，copy uid 修复）、
  超精灵（`m30_compose_alpha_*`）、涅槃（`m30_compose_evolution_*`/`nirvana_*`）、随机精灵
  （`m30_compose_random_ger`）；截图均在 `artifacts/b7_20261221/`。
- **家园 7 条（原 UI 6/7 通过 + up_stage 不可达）**：主城点「魔藤」发
  `0x5152 -> out=1253B`（`home cirrus info ... rows=8`）打开 8 节点生产/领奖面板；
  左滑后点「任务大厅」打开家园任务/悬赏 NPC 面板（`0x5141 out=103B`、
  `0x514B out=863B`、`0x5150 out=630B`，`home task_info rows=7`、
  `bounty rows=5 accept=0/3`）；原 UI 已验任务大厅/悬赏/`0x514D` 开始·停止·上架·
  悬赏上限·计时结算流程、魔藤战斗（`m33_home_cirrus_win`）/体力生产/领奖、积分兑换
  （`m33_home_exchange_20261222.jpg`）；截图 `m33_home_task_hall_20261221.jpg`、
  `m33_home_cirrus_*.jpg`。`0x5145 cs_home_up_stage` 不可达：唯一调用点
  `PM_LayerHomeLandBook::onLevelUpClick`，面板仅由 `PM_LayerHomeMainStruct::onWorkBookClick`
  打开，而 struct 只在 `PM_LayerHomeLandBook::onCloseClick`/`toGoHome` 创建；
  `PM_LayerHome::initFunctions` 无 401 绑定，主城 UI 树实测无 401/家园节点（仅种植园），
  截图 `artifacts/b7_20261221/m33_up_stage_main_city_20261222.jpg`。
- **M36 王者争霸基础帧（原 UI 入口不可达，未做 arm64）**：`createEntryDialog`
  返回 0、赛场菜单无 KingRace 项，无法打开 `PM_LayerKingRaceInterface/Replay`；
  本轮只完成协议级断言（`vertical_slice` 396 ×2 / `persistence_check` 249）。
- **M37 公会成员权限与弹劾列表（原 UI 成员面板通过）**：主城公会（888,1722）打开
  `TK_LayerUnionMain`，实收 `0x3426→0x3427 out=9B`（会长 count=7）与
  `0x340F→0x3410 out=3B`（status=0/count=0）；点左侧成员（`TK_NodeUnionButton`
  type `0x25a`）实收 `0x344C→0x344D out=7B`（`allowed=1 rows=1`），打开原
  `TK_LayerMemberManager` / `TK_LayerUnionMemberList`，显示 `vsh11106`（会长）与
  `guest_3`（成员）两行，无 SIGSEGV；截图 `artifacts/m37_guild_members_20261221.png`。
  成员账号视角弹劾按钮与公会写操作未验（仍为 STUB）；验收用 `/tmp/pkq_b7.db` 副本，
  事后已恢复 12381 原服务与数据库。
- **M38 公会管理写命令（公告/口号写帧通过原 UI）**：公会大厅底部公告 `修改` 打开
  `TK_LayerUnionNoticeChange`，输入后点确定实收 `0x340D in=10B -> 0x340E out=12B`
  （status=0，DB `guild.notice` 更新）；左侧 `管理` 打开 `TK_LayerUnionManager` →
  `公会口号` → `TK_LayerUnionChangeSlogan` 点确定实收
  `0x3438 in=32B -> 0x3439 out=34B`（status=0）；截图
  `artifacts/m38_guild_notice_20261221.png`。踢人/职位/弹劾按钮未逐项 UI 点击，
  由 `vertical_slice` 403 ×2 / `persistence_check` 252 覆盖；验收后恢复 12381 原服务。
- **M39 公会申请/搜索/日志/邀请（原 UI 动态日志面板通过）**：主城公会（888,1722）
  打开 `TK_LayerUnionMain` 后点左侧 `动态`（87,460）打开 `PM_LayerUnionLog`，
  服务端实收 `0x3412 in=0B -> 0x3413 out=0B`（`family get_log_list role=1 guild=1 rows=0`），
  原面板正常渲染返回按钮与列表，无 SIGSEGV；截图 `artifacts/m39_guild_log_20261221.png`。
  搜索/邀请/同意/拒绝/取消申请入口需无公会账号或待审申请行，原 UI 未逐项点击，
  由 `vertical_slice` 407 ×2 / `persistence_check` 254 覆盖；验收用 `/tmp/pkq_b7.db`
  副本，事后已恢复 12381 原服务与数据库。
- **M40 StoneWar 基础信息帧（加载阶段通过，列表滚动崩溃）**：原 UI 冷启动加载阶段
  自动发 `0x2A95 in=0B -> 0x2A96 out=19B`（`[world] stone info role=1 open=0 chips=0`），
  `frida_loading_trace2.py` 见 `recv sc=0x2a96` 并正常进入主城；从 `试炼窟`
  滚动列表至「符文争夺」时客户端在 `PM_NodeEntranceIndexUnit::checkWarning`
  发生列表单元格 SIGSEGV（未点击该行，未取得主面板截图）；验收用 `/tmp/pkq_b7.db`
  副本，事后已恢复 12381 原服务与数据库。
- **M41 ItemManager 装备升/降装（原 UI 双向通过，含协议修复）**：验收库为
  `/tmp/pkq_b7.db` 副本 `/tmp/pkq_m41_ui.db`，`build/libgame_fix28.so` 冷启动
  `M5 PASS`。主城队伍 → 角色装备页槽位 `(84,542)`（pos 4）→ `PM_LayerGeneralItemList`
  点「换装」`(901,1941)`，实收 `0x2973 in=25B -> 0x2974 out=18B`（
  `item up_equip role=1 ger=1 pos=4 item=10316 old_ger=0 status=1`，`10316@4` 落库，
  截图 `artifacts/m41_formation_equip_20261221.png`）。阵型宝石面板：主城队伍
  `(94,2119)` → 布阵 `(1029,271)` → 首发精灵阵型宝石槽 `(132,808)` → 原
  `PM_NodeFormationEquipUnit` 点「卸下」`(953,1844)`，实收
  `0x2971 in=9B -> 0x2972 out=10B`（`item down_equip role=1 ger=1 pos=33 item=14101
  status=1`）。验收测试副本给 role1 预置 Type106 宝石 `14101 火魂石LV.1` 及
  `item_equip(1,14101,1,33)`（旧 3503 属 Type65 技能宝石，原 UI `阵型宝石` 只筛
  Type106，不会显示；这是夹具品类补齐而非服务端硬编码）。首次卸下发现 `0x2972`
  第二字段误回 itemUID，客户端 `sc_item_down_equip` 按 `getItemGerID()` 匹配导致槽位不刷新；
  改为回显 gerID 后重建重验，槽位回到 `+`、有效星级 `1→0`、`1/4→0/4`，截图
  `artifacts/m41_gem_down_before_20261221.png` / `artifacts/m41_gem_down_after_20261221.png`。
  验收后恢复 12381 原服务（`/tmp/pkq_b7.db` 启动日志
  `[db] schema at version 52 (was 51)`）；轨迹断言见 `vertical_slice` 409 ×2 /
  `persistence_check` 259（M41 净 +4；phase 71 五条）/ `M41_ITEM_EQUIP.md`。
- **M42 好友添加列表（原 UI「添加好友」标签页通过）**：验收库为 `/tmp/pkq_b7.db`
  副本 `/tmp/pkq_m42_ui.db`，`build/libgame_fix28.so` 冷启动 `M5 PASS (error get=0)`。
  `PM_LayerFriend::create(0)` 打开原层后四个标签页（好友/添加好友/领体力/绝交）
  可见，点「添加好友」`(336,461)` 实收 `0x2dba in=0B -> 0x2dbb out=2B`
  （`[world] friend add list role=1 rows=0`），标签页切换后列表区为空、无 SIGSEGV；
  截图 `artifacts/m42_friend_add_list_20261221.png`。验收后恢复 12381 原服务与
  `/tmp/pkq_b7.db`（v52）；轨迹断言见 `vertical_slice` 410 ×2 /
  `persistence_check` 260（phase 72 一条）/ `M42_FRIEND_ADD_LIST.md`。
- **M43 好友搜索（原 UI 添加好友搜索框通过）**：验收库为 `/tmp/pkq_b7.db`
  副本 `/tmp/pkq_m43_ui.db`，`build/libgame_fix28.so` 冷启动 `M5 PASS (error get=0)`。
  `PM_LayerFriend::create(0)` 打开原层 → 「添加好友」页底部搜索框输入
  `vsi2742` → 提交 IME 并隐藏 SDK 红包浮层后点「搜索」`(937,1970)`，实收
  `0x2dc8 in=9B -> 0x2dc9 out=46B`（`[world] friend explore role=1 query=vsi2742 rows=1`），
  原列表画出 `vsi2742 / 在线 / 等级:3 / 战斗力:1.99千` 一行、无 SIGSEGV；截图
  `artifacts/m43_friend_explore_20261221.png`。验收后恢复 12381 原服务与
  `/tmp/pkq_b7.db`（v52）；轨迹断言见 `vertical_slice` 411 ×2 /
  `persistence_check` 261（phase 73 一条）/ `M43_FRIEND_EXPLORE.md`。
- **M44 王者Boss折扣券信息（原 UI 充值面板通过）**：验收库为 `/tmp/pkq_b7.db`
  副本 `/tmp/pkq_m44_ui.db`，`build/libgame_fix28.so` 冷启动 `M5 PASS (error get=0)`。
  主城顶部充值入口 `PM_ChargeEntry (965,466)` 点击打开原充值面板，实收
  `0x4895 in=4B -> 0x4896 out=8B`（日志两次
  `[world] titleboss discount ticket info role=1 selector=0 rows=0/0`），8 张商品卡
  全部正常渲染、底部均显示「可用代金券：0」，无 SIGSEGV；截图
  `artifacts/m44_titleboss_discount_tickets_20261221.png`。验收后恢复 12381 原服务与
  `/tmp/pkq_b7.db`（v52）；轨迹断言见 `vertical_slice` 412 ×2 /
  `persistence_check` 262（phase 74 一条）/ `M44_TITLEBOSS_DISCOUNT_TICKET_INFO.md`。
- **M45 拳动信息（冷启动原 UI 加载/主城路径通过）**：验收库为 `/tmp/pkq_b7.db`
  副本 `/tmp/pkq_m45_ui.db`，`build/libgame_fix28.so` 冷启动 `M5 PASS (error get=0)`。
  冷启动到主城期间客户端 3 次主动发送 `0x5cf9 in=0B -> out=13B`，日志 3 次
  `[world] punch info role=1 open=0 fights=0 ranks=0 icons=0`；主城正常渲染，
  活动入口按关闭态隐藏，无 SIGSEGV；截图 `artifacts/m45_punch_info_20261221.png`。
  验收后恢复 12381 原服务与 `/tmp/pkq_b7.db`（v52）；轨迹断言见 `vertical_slice`
  **413 ×2** / `persistence_check` **263**（phase 75 一条）/ `M45_PUNCH_INFO.md`。

- **110 联系GM（2026-12-22 复核：原 UI 入口不可达）**：角色信息原面板可正常
  打开/切页/关闭但无可见「联系GM」入口；Frida 找到 CCB 中隐藏的 `CCMenuItemImage`
  （回调 `fn=0x16d18a8`、tap=(915,1025)、enabled=1），其上层 `CCMenu` 的父 `CCNode`
  `visible=0`，且重叠位置 ThemeBoss 按钮（`fn=0x16d2104`，tap=(904,995)）接走点击，
  只发 `0x4859 cs_titleboss_show_history`；点 `(915,1025)/(915,1052)` 均无 `0x2794`。
  新聊天面板仅 世界/本服/系统/公会 tab 与两个「禁言」label，无 GM/反馈 tab；旧
  `TK_LayerChatList` 仍挂屏外 (1552,771)。日志 `0x2794/0x2795/0x2796/0x2797` 与
  `feedback` 写入均 0。截图 `m32_feedback_role_info_no_entry_20261222.jpg` /
  `m32_feedback_chat_tabs_no_gm_20261222.jpg`（`artifacts/b7_20261221/`）；协议/持久化
  由 M32 既有断言覆盖，110 原 UI 不记通过。

---

## C. 最终整机回归（1 项）

- [x] **C1 批 6 收尾全量回归**（2026-12-19，无服务端代码/schema 变更）
  - 收口审计：B 区冻结；B7 只保留“以后每个新玩法按协议断言 + 真机验收走”的规则项；
    B4 三个相邻命令不阻塞闭环；`tools/stub_report.py` 冷启动 155 个桩最高仅 4 次命中
    （`panicbuy/punch/evilIrrupt/titleboss/candy_rank/rushTower/vipCustom/pkqBook_shortInfo`
    等被动信息帧），无高命中核心桩。
  - 冷启动主线/日常逐屏回归（arm64 AVD 1080×2340；服务重启 + 客户端冷启动
    `M5 PASS (error get=0)`）：活动/体力泉水→扭蛋→冒险章节岛(7/6/5)→副本列表→
    3★详情→真实战斗 `30058`（`0x27de in=3B -> out=255B`，日志
    `battle role=1 dungeon=30058 chapter=1006 ... win=1 stars=3 exp=101 gold=101`）
    →结算确定→试炼窟/世界BOSS→道馆→队伍/训练师/转生条件页→个人信息/更换头像框→
    培育室→概率公示→背包→任务→签到→邮箱；登录期与各屏新增 handler 全部实收，
    `adb logcat` 无 `SIGSEGV`/Fatal signal。
  - B5 转生后等级 1 的原生门槛复验：`赛场 (984,2119)` 弹
    `角色等级达到10时开启赛场`，`宝典 (760,1938)` 弹
    `角色等级达到60级时开启宝典`，均无崩溃；符合转生重置等级后的预期。
  - 坐标补齐 `tools/coords.json`：`main_city` 的 gacha/adventure/bag/pvp_menu/task/
    dsign/mail/gerbook、`egg_panel`、`chapter_island`（chapter7/6/5）、`dungeon_list`、
    `dungeon_detail`（sweep `346,1454` / duel `744,1476` / close `988,770`）、
    `battle_result.confirm`（`317,1607`）、`world_boss_panel`、`brood_panel`、
    `bag_panel`、`task_panel`、`dsign_panel`、`mail_panel`，以及各面板关闭/返回坐标。
    转生后当前 `highest_stage=6` 地图不再显示旧第 1 章坐标 `(660,1480)` / `(990,275)`，
    本轮改记实测生效的 chapter 6/5 节点与列表返回 `(1003,390)`，旧坐标保留在 `M8`/
    `NEXT_STEP.md` 历史记录。
  - 录屏与部署：`artifacts/c1_walkthrough_20261219.mp4`（180s，重启+冷启动登录→活动/
    扭蛋/章节/副本/世界BOSS/道馆/转生页/头像/培育室/概率/背包/任务/签到/邮件），
    截图 `artifacts/c1_*_20261219.png`；新增 `tools/deploy.sh`（构建+self-test+ctest+重启+
    端口就绪等待，可选 `--cold-start`），已在 12384 临时库与 12381 上验证；
    `bash tools/m5_launch.sh` 冷启动 `M5 PASS (error get=0)`。
  - 持久化与终态：C1 战斗 `30058` 消耗 1 体力并写库（`level=3 exp=27 energy=179`、
    `dungeon_attempt.used=1`）；服务端重启 + 客户端冷启动后保持；随后从备份
    `/tmp/pkq_c1_before.db` 恢复并清 WAL 重启，终态 role_rank=1 / level=1 / exp=0 /
    gold=48236974 / diamond=12780 / energy=180 / coin_buy_times=2、schema 仍 v40；
    最终再冷启动 `M5 PASS (error get=0)`、无 SIGSEGV。基线 build / `--self-test` /
    ctest 1/1 / `vertical_slice` **308 ×2** / `persistence_check` **207** 全绿。

---

## D. 不需要 arm64 的数值项（对照）

以下属于服务端自建模型，**不用**为每个数值改动上 arm64；只在改帧形状、模板 ID、
新动画/新面板、数值越过 `u8/u16/u32` 或客户端显示边界时回来验证：

- 伤害/暴击/克制公式、成长曲线、Boss 血量、战斗回合；
- 经验/金币/掉落率/概率池、星级判定、扫荡奖励；
- 竞技场积分、世界 Boss 伤害排名规则；
- 扭蛋权重（`BoxStarForDraw`）；
- 各类每日次数、折扣、活动倍率。

---

## 会话估算与推进顺序

口径：**1 个会话 = 1 个可验收切片 + 整套基线 + 文档/提交**；复杂排查或补丁拆成多个会话。
按当前项目“会话数”预算：

| 批次 | 覆盖项 | 乐观 | 常规 | 高风险 | 说明 |
|---|---|---:|---:|---:|---|
| 第 1 批 | A1 扭蛋面板真实闭环 | 1 | **1** | 2 | 坐标/协议已齐，主要看原面板交互 |
| 第 2 批 | A2–A5 副本四个按钮 | 2 | **2–3** | 4 | 扫荡/星级箱/Boss 箱/下一章；可合并但留定位时间 |
| 第 3 批 | A6 真战斗动作流 | 2 | **2–4** | 5 | 最大不确定项：动作/技能 ID、动画节奏、伤害排名 |
| 第 4 批 | A7–A9 入口与推送残留 | 3 | **3–6** | 9 | 冒险入口/图鉴入口/宝典推送，涉及客户端节点或 CCB |
| 第 5 批 | A10–A14 家园五个尾巴 | 3 | **3–5** | 6 | 每个小尾巴 0.5–1 会话 |
| 第 6 批 | A15–A16 龙穴与转生入口 | 2 | **2–5** | 7 | 龙穴 CCB 空成员与转生按钮定位可能耗时 |
| **A 区合计** | 已实现 16 项 | 13 | **18–22** | 25–30 | 当前最优先 |
| B 区 | 未实现功能做完后的真机验证 | 10 | **13–16** | 20 | 每开新面板/新协议帧给 1–2 会话 |
| C 区 | 批 6 全量回归 | 1 | **2** | 3 | 坐标录入 + 录屏 + 部署 |
| **总计** | A+B+C | **24** | **约 35（32–40）** | 约 50 | 只清 A 区约 2–3 周节奏 |

### 推进规则

1. **A 区 16 项已全部 `[x]`（2026-12-18）**；现在进入 B 区，按 B1→B7 顺序，每批先写协议断言，再补一次 arm64 原面板验收。
2. 单项验证中若发现协议字段/入口结构问题，当场转实现 + 断言 + 文档，不另起新功能。
3. C 区留到 B 区完成后的批 6 收尾。
4. 纯数值调整不占真机会话，继续走 `vertical_slice` / `persistence_check`。
5. 每个会话结束必须保留：验证命令、截图/工具输出、库状态或断言记录，并在本清单勾选。

---

## 统计

| 分区 | 数量 | 说明 |
|---|---:|---|
| A 已实现并真机确认 | **16** | A0–A4 全部勾选 |
| B 后续切片与真机验收 | **全部落地** | 含协议级通过、不可达留证与 B7 原 UI 记录 |
| C 最终整机回归 | **1** | 批 6 收尾，已勾选 |
| **合计** | **全部完成** | 清单转为回归与留证索引 |
