# M29 分解炉（ItemManager 五条命令，schema 仍 v48）

## 1. 协议与客户端形状

- `cs_item_decompose 0x2994 -> 0x2995`：请求 `{u16 count, count×{u8 kind, u64 uid}}`
  （`PM_LayerHomelandCompose::sendResolve`）。`kind`：
  `1` 精灵（`ger` uid）、`2` 装备/精灵装备（item id，含宿敌/普通装备）、
  `3` 符文（Type 57..60/81..88）、`4` 训练师装备（Type 47..55/112..114）、
  `5` 特性书（item id，查 `xml/decompose_book`）。单次炉内 `1..4` 合计上限 10
  （`commonconfig choose_max_number=20` 的安全上限；协议数组上限 1000）。成功回复
  `{u8 status=1, u64 decomposeID, u16 n, n×rewardRow}`；失败 `{u8 2}`。
- `cs_item_decompose_again 0x2999 {u64 decomposeID} -> 0x299A`：消耗 1 个还原药剂
  （`20036`）替换上次分解奖励，成功 `{u8 1, u64 newID, u16 n, n×row}`；
  无药剂 `u8 5`；ID 不匹配/非法 `u8 2`。
- `cs_item_decompose_by_money 0x2997`（空）`-> 0x2998`：不耗药剂，扣 **30 钻石**
  替换奖励，成功 `{u8 1, u16 n, n×row}`；无 pending/钻石不足/替换失败 `u8 2`。
- `cs_item_decompose_by_money_cost 0x299B -> 0x299C`：`{u8 1, u32 30}`。
- `cs_item_decompose_again_cost 0x299D -> 0x299E`：`{u8 1, u16 1, u8 6,
  u32 (20036<<16)|1}`。
- `rewardRow` 是 `PM_RewardView::readRewardTemplateValue` 行：`u8 type, u32 value`；
  type 3 = 徽章（数值），type 6 = `(item_id<<16)|count`（含 `20037` 奥义结晶，
  它只是 `ItemManager::updateResolveCoin` 的展示伪道具，不是背包行）。
- 客户端关键字节：`ItemManager+0xc0` decomposeID、`+0xc8` resolveCost、`+0x410`
  选中列表、`+0x420` 奖励列表；`+0xcc` 6×7 材料格；主面板用
  `+0x1f0/+0x1f8/...` 与 `getSubDivisionArray(0x6a)`，`TK_LayerRewardMore`
  读 `+0x420/+0x270` 发 `0x2999`。`+0x1e8` 显示 `resolveCost` 与
  钻石（`TK_RoleData::getGold` + `getGoldBoune`）比较，因此 `0x2997` 扣钻石。

## 2. 服务端模型

- `include/pkq/catalog.hpp` / `src/catalog.cpp`：
  - `EquipDecomposeExp(kind, star)`：解析 `xml/item/equip_decompose` 的
    `ger`(1) / `gerEquip`(2) / `gerStone`(3) / `trainerEquip`(4) 星级经验表
    （`ger 2..7 = 0.2/1/5/28/70/177`，`gerEquip 1..7 = 0.2/0.5/1/5/28/70/177`，
    `gerStone 2..6 = 1/25/148/800/2500`，`trainerEquip 1..5 =
    125/250/500/1000/2000`）。
  - `DecomposeGrade(value)`：按 `xml/item/equip_dec_grade` 阈值
    `0/10/100/1000/5000` → 等级 0..4。
  - `FindDecomposeBook(item_id)`：解析 `xml/decompose_book` 158 行
    （`11001..13076` → `20132 修行积分 ×800|15000`）；`xml/book_decompose`
    无代码引用不读。
  - 启动日志：`[catalog] decompose: 158 特性书 rows, 5 grade thresholds,
    exp ger(7)=177.0 gear(7)=177.0 rune(5)=800.0 trainer(5)=2000.0`。
- `include/pkq/world.hpp` / `src/world.cpp`：
  - `PendingDecompose` 按 role 存于进程内 `std::unordered_map<int64_t,
    PendingDecompose>`；存输出来源分类（`ger_exp/count`、`exclusive_*`、
    `gear/rune/trainer_tier_exp/count`、`fixed_book_items`、grade、`input_count`
    与上次奖励快照）。**不新增持久化表/列**：重启后 pending 失效（旧
    decomposeID 被拒），而道具/精灵/钱包变化已由 `SaveRole` 落库。
  - 奖励公式（服务端自建，按经验量缩放）：`badge = round(total_exp*0.25*
    grade_scale)`，`resolve = round(total_exp*0.04*grade_scale)`，`grade_scale =
    1 + 0.25*grade`（0..4 → 1/1.25/1.5/1.75/2）；每类随机噪声 0.75..1.25
    （类型 2/3 输出按类别/星级汇总为对应矿石 `20101+tier`、符文 `21176+tier`、
    训练师 `20101+tier`；宿敌/独占 → `34100`；精灵 → `20035` 神奇果实与
    `32106` 月球石；特性书固定 `20132`）。`tier = clamp(star-1,0,3)`。
  - `OnItemDecompose` 先完整校验（炉上限、精灵存在且不重复、背包数量、类别匹配、
    特性书表项）→ 原子消耗输入与精灵 → 生成/应用奖励 → `SaveRole` → 删除精灵推
    `PushGerRemoved`、背包变化推 `PushBagRefresh` → 回 `0x2995` → 钱包推送
    `PushCurrency`/`PushWalletCurrency(0x27D8 resolve)`。
  - `OnItemDecomposeAgain` 校验 ID/药剂/可替换性后先扣旧奖励再消耗 1 药剂并生成
    新奖励（ID 递增），避免重复发奖；`OnItemDecomposeByMoney` 同理扣 30 钻石并
    保留同一 pending ID（客户端无新 ID 字段）；两条均 `SaveRole` + 刷新背包 +
    钱包推送。`CanReplaceDecomposeRewards` 在扣旧奖励前确认当前奖励仍归角色所有，
    防止玩家花掉奖励后再重 roll 套利。
  - `ResponseCommandFor` 无需额外 case：五组请求/应答均相邻 +1（`0x2994→0x2995`
    等），`src/main.cpp --self-test` 增加 5 条映射断言。
  - 生成的 `src/generated_handlers.cpp` 里同名 STUB 被 `World::HandleCommand`
    的 5 个 case 覆盖，保持死代码。

## 3. 测试

- `tools/vertical_slice.py`：新增 7 条步骤（分解炉切片）：
  - 两条成本查询回复（1 还原药剂 / 30 钻石）；
  - 空列表、类别不匹配（5047 走 kind2）、11 件炉内材料均拒绝且不改角色；
  - 精灵+装备+符文+训练师装备四类输入成功：返回 ID、徽章/奥义结晶/果实/月球石/
    主矿石/符文矿石奖励、0x27D8 钱包推送、精灵删除、背包消耗与奖励入包；
  - `0x2999` 消耗还原药剂、替换旧奖励并返回新 ID，旧 ID 被拒；
  - `0x2997` 扣 30 钻石、不耗药剂、替换奖励并推钻石/徽章/奥义结晶；
  - 特性书 kind5 从 `decompose_book` 固定获取 `20132×800` 且钱包不变；
  - 与 109 商店切片合计 **350 PASS ×2**（fresh DB 两次）。
- `tools/persistence_check.py`：`SCHEMA_VERSION=48` 不变；新增 phase 59（4 条）：
  种子钻石 5000、背包材料后 `0x2994` 消耗并持久化徽章/奥义结晶/修行积分；
  0x2999 消耗最后 1 药剂替换奖励并再请求返回 5；0x2997 扣 30 钻石再次替换且
  数据库一致；SIGKILL 重启后背包/钱包/数据库保持、旧 pending ID 与 by_money
  均返回 2；完整运行 **229 PASS**。

## 4. 验证与 arm64 原 UI 验收

- `cmake --build build -j8`、`./build/pkq-server --self-test`（all passed）、
  `ctest --test-dir build`（1/1）全绿。
- 2026-12-21 arm64 原 UI 验收（`/tmp/pkq_b7_m29.db` 副本，`m5_launch.sh`
  冷启动 `M5 PASS (error get=0)`）：主城横向滑到合成炉（824,1371）→ 合成炉 →
  「分解炉」（837,522）打开 `PM_LayerResolveMain`；进入面板时客户端实发
  `0x299B→0x299C` / `0x299D→0x299E` 成本查询。点材料环空槽 →（540,816）
  打开 `PM_LayerResolvePackage`，切「训练师装备」tab，选「精灵王的手表」
  15618（5 星）→ 确定；面板显示评分 `2000.00`、质量「史诗」。点「分解」
  （798,1872）弹出高星确认框，点确定后实收 `0x2994 in=11B -> 0x2995 out=26B`；
  服务端日志 `[world] item decompose role=1 entries=1 furnace=1 id=1 badge=819
  resolve=124 items=1`，推送 `0x2984/0x296D/0x277D/0x277F/0x27C3/0x27D8`；
  奖励弹窗显示「徽章*819 / 奥义结晶*124 / 超级能量源矿*18」，无 SIGSEGV。
  DB 核对：`item` 消耗 15618×1、增加 20104×18（超级能量源矿）；`role` 徽章
  `2220→3039`、`resolve_coin 0→124`。截图
  `artifacts/b7_20261221/m29_decompose_pick_20261221.jpg` /
  `m29_decompose_reward_20261221.jpg`；验收后恢复 12381 原服务与 `/tmp/pkq_b7.db`。
