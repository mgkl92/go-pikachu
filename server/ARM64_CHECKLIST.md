# ARM64 真机确认清单

> 口径：本清单只收**必须用活着的原客户端确认**的项目——入口能否点进去、面板能否画出来、
> 动画/场景能否播放、推送能否当场刷新、协议形状/模板 ID 是否被客户端接受、是否 SIGSEGV。
> **纯服务端数值调整**（伤害公式、成长、奖励、概率、AI 等）不在此列，改完跑服务端基线即可。
> 当前可用客户端：本机 arm64 AVD（`pkq`，no houdini）+ fix27/28；
> 基线：`build` / `--self-test` / `ctest` / `vertical_slice` **266 ×2** /
> `persistence_check` **183**；schema **v35**；最近提交 `69d1353`。

图例：`[ ]` 待验，`[x]` 已验。每一项的完成标准均为“在原面板/真实客户端中操作成功，
无 SIGSEGV，画面/数值与库一致；不能用 frida 直接 `create` 面板代替原入口，除非该项
明确是在还入口债”。

---

## A. 已实现，只欠 arm64 真机确认（16 项）

### A0 扭蛋 / 宝箱商店

- [ ] **A1 扭蛋面板真实闭环**（`M27_GACHA.md`）
  - 入口：主城 `(428,970)` → `PM_LayerNewEgg`；精灵球「购买1次」`(920,1040)`。
  - 确认：三卡顺序 `24001/24002/24100`、价格 `400/4000`、免费按钮次数
    `[0,0,0,0,0,0,5,1]`、物品抽/钻石抽/十连、结果弹窗动画、货币/道具顶栏即时刷新。
  - 当前证据：只用 `frida_box_shop_result.py` 注入过 `0x2EE4` 验证弹窗渲染；
    协议断言在 vs 第 32 节 / pc phase 47，**未连真服务端点原面板**。
  - 工具：`tools/frida_box_shop_result.py`、`tools/frida_ui_text.py --nodes`、
    `tools/coords.json`。

### A1 副本 / 战斗链

- [ ] **A2 副本扫荡**：`cs_battle_dungeon_raids 0x27E6 → 0x27E7`
  - 在 `PM_LayerDungeonUnit` 点扫荡，确认 3 星门槛、次数、体力、奖励飞入/背包同步。
- [ ] **A3 星级宝箱**：`cs_battle_star_reward 0x27E9`
  - 章节页宝箱达到门槛后可领、重领拒绝、`rewardState`/图标即时变灰。
- [ ] **A4 章节 Boss 宝箱**：`cs_battle_obtain_boss_reward 0x27F1`
  - 通关 Boss 后红点/领取、金币与 8 组道具到账、重进面板状态保持。
- [ ] **A5 下一章解锁/切页**
  - 第 1 章通关后第 2 章解锁、页签/章节岛状态即时变化，返回再进保持。
- [ ] **A6 真战斗动作流 / 伤害排名**
  - 当前 `sc_fight_request` 仍是 `mode 0` 空动作流，结算页伤害排名显示 `0(0%)`。
  - 确认：技能/动作播放不空指针、回合节奏正常、HP/结算数字与排名一致；
    改 `mode` 或新增技能/动作 ID 后必须再验一次。

### A2 入口 / 图鉴 / 宝典

- [ ] **A7 主城「冒险」原入口**
  - 当前 type 303 节点为空 + fix28 隐藏，靠 `tools/frida_open_chapter.py` 直开
    `PM_LayerAbsolvedIland`；需把原入口修通后从主城点击确认章节岛 → 副本链。
- [ ] **A8 图鉴面板入口与刷新**
  - 当前 `PM_LayerPokedex::create` 只有战役层会调，主城进不去；`0x2D54/0x2D59`
    只在加载时发。
  - 确认：能从原入口打开面板、tab/宝箱状态正确、`0x2D5B` 领取、`0x2D57` 推送当场刷新区块。
- [ ] **A9 宝典残留**
  - `0x5AAD` 详情红点、`0x5AAC/0x5AB5` 推送是否让开着面板即时变化。

### A3 家园 / 种植尾巴

- [ ] **A10 收获奖励弹窗尾巴**：`0x4ef6` 的 `PM_RewardView::readRewardTemplateValue`
  奖励尾巴，确认收获弹窗奖励图标/数量正常。
- [ ] **A11 地块解锁**：`0x4ef1`，需先改 `get_info` 下发形状；确认解锁后格子状态和扣费。
- [ ] **A12 朋友家园**：`0x4eef/0x4f04`，确认能打开朋友地块/操作，不崩。
- [ ] **A13 家园合成**：`0x4f05/0x4f09/0x4f0b`，确认合成入口、产物与材料扣除。
- [ ] **A14 守护精灵 / 交配**：`0x4ef9/0x4efb`，确认面板与状态刷新。

### A4 龙穴 / 转生

- [ ] **A15 龙穴面板入口/渲染**（`M23_DRAGON.md` / `M24_GUILD_PLANE.md`）
  - 协议已在真实 `PM_DragonManager` 验过五条回包，但 `PM_LayerDragonMain::init`
    仍可能在 `PM_NodeSmallBossPoint::create`/CCB 成员槽位空指针崩；需从公会飞机页
    真实入口打开并确认 20 岛、宝箱、攻击/伤害 UI。
- [ ] **A16 转生入口与 UI**（`M19_TRANSMIGRATION.md`）
  - 转生按钮还没在训练师页真机定位到；确认 `0x27B7→0x27B8`、
    `0x27B5→0x27B6` 从原按钮触发，道馆 11 开启且重启保持。

---

## B. 尚未实现，做完后必须补真机（约 7–10 项）

> 这些功能协议/服务端可先做并用 `vertical_slice`/`persistence_check` 验；
> 但首次接入原面板、首次出现新协议帧/新模板 ID 时必须上 arm64 一次。

- [ ] **B1 扭蛋剩余三条**：`cs_box_item 0x2EE1`、`cs_box_item_multi 0x2EED`、
  `cs_box_shopboxdtl 0x2EF4`（宝箱详情/开箱/奖池展示）。
- [ ] **B2 活动中心 / 日常系统**：`0x4971 cs_idolking_info`、
  `0x5A45 cs_gerPark_time`、`0x2E7D cs_activity_get_list`、
  `0x2EA9 cs_activity_sign_emperor_info`、`0x2649 cs_questionnaire_info`，
  接日常条件 `2012` 招财 / `130` 活动中心领体力。
- [ ] **B3 其余高命中桩对应的原面板**：`0x2D51 cs_gather_get_list`、
  `0x608E cs_pkqBook_bit_flag`、`0x348B cs_race2_knockout_fighter`、
  `0x38A8 cs_trumpet_recent_list`、`0x4015 cs_maintask_bit_flag`、
  `0x41A3 cs_trainerRear_info`（按 `stub_report.py` 的实际命中面板逐个验）。
- [ ] **B4 飞机技能/升级**：`0x3a08` / `0x39d3`，确认飞机页技能与升级交互。
- [ ] **B5 转生真实规则**：等级归 1 / 等级上限 +300 等落地后，确认角色面板/道馆/
  成长界面同步，不只是 `role_rank` 加一。
- [ ] **B6 概率公示面板**（如实现）：`cs_rate_info 0x5B69 → 0x5B6B`、
  `cs_rate_class 0x5B6C → 0x5B6F`、`cs_rate_search 0x5B70 → 0x5B71`；
  确认主城 `PM_NodeRateEntrance` 进入 `PM_LayerRateMain`、分组列表、万分比显示、
  搜索过滤正常。
- [ ] **B7 其他新面板/新协议**：以后每个新玩法按“协议断言 + 一次 arm64 原 UI 验收”走，
  不要只交协议测试就宣称闭环。

---

## C. 最终整机回归（1 项）

- [ ] **C1 批 6 收尾全量回归**
  - 冷启动完整主线/日常流程逐屏点通，所有新 handler 无 SIGSEGV；
  - 把新增坐标写入 `tools/coords.json`（扭蛋入口 `(428,970)`、按钮 `(920,1040)`、
    章节 `(540,1550)`、副本 `(660,1480)`、决斗 `(744,1476)`、结算确定 `(317,1607)`、
    返回 `(990,275)`、试炼窟入口 `(798,2119)` 等）；
  - 录屏、部署脚本、`m5_launch.sh` 验 `M5 PASS (error get=0)`。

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

## 统计

| 分区 | 数量 | 说明 |
|---|---:|---|
| A 已实现待真机 | **16** | 当前最紧急，优先清 A1–A9 |
| B 未实现、实现后必验 | **约 7–10** | 取决于每批新开多少原面板 |
| C 最终整机回归 | **1** | 批 6 收尾 |
| **合计** | **约 24–27 项** | 按独立验收场景计，压缩成大功能块约 10 类 |
