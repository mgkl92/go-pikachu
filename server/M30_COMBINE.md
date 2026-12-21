# M30 合成炉（`PM_ComposeInterface` / `PM_ComposeMgr`，schema 仍 v48）

## 1. 协议与客户端形状

九条请求/应答均成对相邻（+1），`src/main.cpp --self-test` 增 9 条
`ResponseCommandFor` 断言。`cs_combine_do 0x3391` 的应答是
`0x3392 sc_combine_fail {u8 code}`，**0 = 成功**（结果另外由推送下发），
失败码：`1 BadRequest / 2 NoCoin / 3 NoDiamond / 4 BadTarget /
5 NoGer / 6 Unsupported / 7 ItemShort`。

| 请求 | 应答 | 载荷 / 说明 |
|---|---|---|
| `cs_combine_info 0x3397` | `0x3398` | 空请求；`{u32 deadline=0, string luckyName="", u16 n=0 gerStars, u16 m=0 itemStars}`（`PM_LayerComposeMain::onServerMsgRecv` 读 `u32 + string + u16 数组 + u16 数组`，空列表走普通合成页） |
| `cs_combine_mega_info 0x3399` | `0x339A` | 空请求；`u16 count, count×{u16 megaGerID, u64×3, u16 itemRows, itemRows×{u32×4}, u16 gerRows, gerRows×{u32×4}}`；返回 `xml/description/mega` 过滤后的 **20** 行（三次 u64 与材料表为 0，mega 合成无额外材料） |
| `cs_combine_do_mega 0x339C` | `0x339D` | `{u16 megaGerID, u64 baseUID}`；`u8 status`（0 成功 / 5 精灵或映射不存在） |
| `cs_combine_decompose_birds 0x339E` | `0x339F` | `{u16 tabTypeID, u16 count, count×u64 uid}`；`u8 status, status==1: u16 num`；`tabTypeID` 只能 47150（换 22057×count）或 38060（换 22058×count），全部 uid 必须属于该类型且不重复 |
| `cs_combine_evolution 0x33A0` | `0x33A1` | 空请求；`u16 count, count×{u64 uid, u16 flag=1}`；**只列 38060**（见 §2 涅槃说明） |
| `cs_ger_mirror_info 0x28EF` | `0x28F0` | 空请求；`{u64 oldUID, u16 newTypeID, u16 count, count×u32 costs}`；无 pending 时 `(0,0,[500,1000,2000])`（star 5/6/7 → +0x84/+0x88/+0x8c） |
| `cs_ger_mirror_convert 0x28F1` | `0x28F2` | `{u64 gerUID}`；`{u8 code, code==1: u16 newTypeID}`；`1 OK / 2 NoDiamond / 3 InvalidGer / 4 BadStar / 5 NoTarget` |
| `cs_ger_mirror_commit 0x28F3` | `0x28F4` | `{i8 choice}`（`ReadU8` 后 cast）；`u8 code`：`1 Done / 2 Abandoned / 3 Failed` |
| `cs_combine_do 0x3391` | `0x3392` | `{u8 kind, u16 param2, u8 param3, u16 count, count×u64 uids}`；`{u8 code}` |

`cs_combine_do` 成功时客户端依赖的**带外推送**：

- `sc_combine_ger 0x3393`：`u16 count, count×{u16 typeID, u16 level, u8 star}`，
  末尾 `u16 0`；`PM_LayerComposeMain::sc_combine_ger` 追加新精灵并播合成动画。
- `sc_combine_equip 0x3394`：`u16 count, count×{u16 itemID, u32 number, u16 level(0),
  u8 star}`，末尾 `u16 0`；`PM_LayerComposeMain::sc_combine_equip` 追加新装备。
- `cs_combine_do` 的 `kind` 语义（`PM_LayerComposePlatform::goCompose` 发
  `0x1d0=4→kind2 / =5→kind3 / 其它→kind1`，`PM_LayerComposeAllMain::OnUnionClick`
  直接发 `kind4`）：

| kind | 含义 / 校验 |
|---:|---|
| 1 | 模板配方：`param2` = `xml/item/combine` 的 `id`，`param3` = recipe `type`；`uids` 必须等于 `material` 多重集（物品 id 可重复），扣 `coin` 金币；`type1` 目标为精灵（生成 ger 并入 `ger` 表 + 推 `0x28EA`/`0x3393`），`type2` 目标为物品（入包 + 推 `0x3394`） |
| 2/3 | `param2` 命中配方表时按 kind1 处理；否则按随机合成，`param3` = 随机类别 1..7 |
| 4 | 批量随机合成：`uids` 为 `param3` 类别的一批物品/精灵 uid（数量须为 5 的倍数），每组 5 个总价 = `RandomCombine[category][star]` 金币，产出组数 = `count/5` 个同组星+1 目标 |
| 5 | 升星石合成：恰 3 个物品，须落在同一 `(star, type family)` 档（见下），扣固定 10M/50M 金币，随机产出同类型下一星 |
| 6 | 训练师 Z 装备升阶：`param2` = `zequip_trainer_compose.aim_id`，全部 uid 必须等于该行 `need_id` 且数量 = `need_num`，扣 `coin_num` 金币（`coin_id` 必须 20007），产出 `aim_id` |
| 7 | 阵型装备升级：`uids[0]` 为目标物品 id，由 `FindTrainerZComposeByNeed(uids[0])` 反查行；`uids.size()==need_num` 且全部 uid 等于 `need_id`，扣 `coin_num` 金币，产出该行 `aim_id` |
| 8 | 超梦/阿尔法合成：两个不同 uid 精灵，按 `alphager_compose` 的 `ger1/ger2` 查配方，消耗对应 `item1/item2` 两堆材料，产出 `target`（如 47230+47250+20843×100+20844×100 → 38010） |
| 9 | 远古涅槃：4 个 47150（暗金.七夕苍鸾），等级按 `compose_ger_need_levels`（0/100/200/300）排序门槛，再消耗 `compose_use_item_num`（100）×`compose_use_item_id`（22056 凤凰精血石），产出 `compose_target_typeid`（38060） |
| 其它 | 返回 `6 Unsupported` |

## 2. 服务端模型

- `include/pkq/catalog.hpp` / `src/catalog.cpp`：
  - `CombineRecipeProto`：解析 `xml/item/combine` 115 行（`id/coin/type/target/material`；
    type1 为精灵配方 49 行、type2 为物品配方 66 行；材料数 2/3/4/5）。
  - `RandomCombineCostProto`：解析 `xml/item/RandomCombine` 7 段（Monster/Item/
    TrainerEquip/accelerateEquip/exclusiveEquip/TrainerNewEquip/NewEquip）星级→金币表。
  - `ItemInRandomCategory(type, category)` 严格对齐客户端
    `NSGameHelper::get*ItemsFromItemManagerByStar`：
    - 1 = 精灵（按星与 `enchantType != 0` 过滤，排除 `xml/general` 的 2..9 经验卡）；
    - 2 = 装备：所有物品类型，排除 61/62（速度装备）与 108..111（能量装备）；
    - 3 = 训练师装备：47..55（`ItemManager+0x1a8` 去掉 112..114）；
    - 4 = 加速装备：仅 61、62；
    - 5 = 专属装备：101..104（`getSubDivisionArray(0x65..0x68)`）；
    - 6 = 训练师新装备：112..114（`ItemManager+0x1e8`）；
    - 7 = 能量装备：108..111（`ItemManager+0x380`）。
  - `CombineMegaProto`：`xml/item/megaGer` 白名单 + `xml/description/mega`
    25 行 → 过滤后 20 行（`gerID → megaGerID`，`rank=5`）。
  - `MirrorRangeProto`：`xml/mirror` 3 行，star 5/6/7 → `[minTID,maxTID]`
    （5010..5150 / 6010..6100 / 7010..7200）。
  - `TrainerZEquipComposeProto`：`xml/zequip_trainer_compose` TSV（`aim_id
    need_id1 need_num1 need_id2(20007) need_num2`；`need_id→recipe` 首次命中优先）。
  - `AlphaGerComposeProto`：`xml/alpha_ger_equip/alphager_compose` TSV（8 行）。
  - `xml/commonconfig` 合成键：`compose_target_typeid=38060`、
    `compose_use_item_typeid=22056`、`compose_use_item_num=100`、
    `compose_ger_need_level1..3=100/200/300`；`compose_ger_need_levels()` 为
    `{0,100,200,300}`（slot 0 是选中的基础精灵，无门槛）。
  - 启动日志：`[catalog] compose: 115 recipes, 39 random costs, 20 megas, 3 mirror
    ranges, 8 alpha recipes, 44 supergeneral rows (target=38060 item=22056 x100)`。
- `include/pkq/world.hpp` / `src/world.cpp`：
  - 命令常量、`CombinePlan`（`gold_cost/diamond_cost/consume_items/remove_gers/
    add_gers/add_items`）、`PendingDecompose` 风格的进程内 `PendingMirror`
    （`pending_mirrors_`，重启失效，不落库）+ `next_combine_serial_` 确定性
    `mt19937_64` 种子（role id + 序列号）。
  - `PlanCombineRecipe` / `PlanRandomCombine`：先完整校验再原子扣费/扣物/改精灵，
    成功后 `SaveRole`，然后推 `0x28BE` 删除、`0x28EA` 新精灵、`0x3393` 合成精灵、
    `0x3394` 合成装备、`0x2984` 背包、`PushCurrency` 钱包；失败不写库不改背包。
  - `PlanRandomCombine` 用 `Catalog::HasRandomCombineCost(category, star)` 判断成本
    是否存在，不再把 `cost == 0` 当成非法：`xml/item/RandomCombine` 的 `Item` 类
    star 1..4 合法成本就是 0（2026-12-21 原 UI 3 星装备随机合成发现并修复）。
    批量随机同一批禁止自喂（新产出在组间合并，不参与本批材料计数）。
  - 升星石 `StoneMode`（`ResolveStoneMode`，star5 / star6 各四档）：
    star5：type 57..60 → mode1/10M；41..44 → mode2/50M；85..88 → mode6/10M；
    81..84 → mode5/50M。star6：57..60 → mode3/10M；41..44 → mode4/50M；
    85..88 → mode7/10M；81..84 → mode8/50M。目标为该 type 的 star+1 随机一件。
  - 超精灵表单独存 `super_gers_`（`xml/supergeneral` 的 `<sgeneral>` 根，
    38010..38060/47150/47230/47250 只在此表），`FindAnyGer` 同时查普通与超精灵；
    `Repository::SaveGers` 的 UPDATE 已把可变 `type_id` 一起持久化（mega/mirror
    会原地改 type_id，之前重启会回退）。
  - 涅槃 `cs_combine_evolution 0x33A0` **只列 38060**（flag 1）：客户端
    `PM_NirvanaRoleMainLayer::getIsGerEvloutionById` 以 map 中存在即视为已进化并
    禁止分解，列出 47150 会锁死其分解；47150 的分解走 `0x339E`。
  - `cs_ger_mirror_info/convert/commit`：convert 校验精灵存在、星 5..7、目标
    区间内存在与当前 type 不同的同星普通精灵，生成 `PendingMirror` 并检查钻石
    （成本 500/1000/2000）；commit(1) 再次校验余额/持有后扣钻石、改 `type_id`、
    `SaveRole` 并推新精灵与钱包；commit(2) 免费放弃；无 pending 且 choice≠2 返回 3。
    客户端 `PM_LayerMirrorMain::onTransformClick` 的余额比对读的是
    `getGold()+getGoldBoune()`（金币显示），服务端实际按 `role->diamond` 扣费并推
    `0x277F` 钱包；协议级按钻石落库，原 UI 待 arm64 验收确认文案/余额一致性。

## 3. 测试

- `tools/vertical_slice.py`：新增 **18** 条 step（fresh role `account+"c103"`）：
  - info 空帧 + mega info 20 行；失败路径（余额不足=2、未知配方=4、未知 kind=6、
    空 stone=1）不变更角色；
  - kind5 50M 金币 → 6 星 Type 41；kind1 物品配方 1501（10504×2+200k→10507）；
    kind1 精灵配方 701（7030×3→7090 推 0x3393）；
  - kind2/3/4 随机类别 2（500k、1M 批 2 组）→ 6 星非 61/62/108..111 输出；
    kind3 类别 1 五只 5020 → 6 星精灵并保留未选 starter；
  - kind6（16401×3+10M→16501）；kind7 阵型装备升级（16401×3+10M→16501）；
    kind8（47230+47250+100×20843/20844→38010 8 星）；kind9 低等级拒绝=4；
  - mega 5020→7190（推 0x28BE+0x28EA）与 stale uid=5；birds 47150×2→22057×2、
    38060→22058；mirror info/convert/commit(1) 扣 2000 钻石/abandon(2)/missing=3/
    8 星=4。
  - 完整运行 **368 PASS ×2**（fresh DB 两次）；2026-12-21 追加 1 条 category-2
    3 星零金币随机合成回归，当前全量 **414 ×2**。
- `tools/persistence_check.py`：`SCHEMA_VERSION=48` 不变（合成/涅槃/镜像均复用
  `role/ger/item/save`，pending 只在进程内）；新增 phase 60（3 条断言）：
  SQL 注入金币 60M/钻石 5000、7030×3/16401×3/22056×100 与 4×47150（等级
  1/100/200/300）及 5020、7090；验证 kind9 → 38060、birds 38060 → 22058、
  kind7 → 16501、mega 5020→7190、mirror convert/commit 扣 2000 钻石，检查 SQL
  行；SIGKILL 重启后钱包/背包/精灵/mirror pending 失效（info 归零、commit 返回 3）
  且数据保持；完整运行 **232 PASS / ALL CHECKS PASSED**。
- `cmake --build build -j8`、`./build/pkq-server --self-test`（all checks passed）、
  `ctest --test-dir build`（1/1）全绿。

## 4. arm64 原 UI 验收与剩余

- 2026-12-21 原 UI 随机合成闭环通过（`/tmp/pkq_b7_m29.db` 副本）：主城横向滑到
  合成炉 → `PM_LayerComposeMain` →「随机合成」；点空槽（540,862）打开
  `PM_LayerGeneralItemList`，切「装备」tab 选 3 星牧神装备并「放入」；依次放满
  5 格（图腾/黄金之心/山羊角/面具/铁甲），面板显示 `4星 装备+0`、消耗金币 0。
  首轮提交暴露服务端把 `cost==0` 当非法导致 `0x3391` 被拒且不改库；修复
  `PlanRandomCombine` 成本存在性检查并加回归断言后，重启服务 + 冷启动重试：
  点「合成」（540,1600）实收 `0x3391 in=46B -> out=1B`，日志
  `[world] combine do role=1 kind=2 p2=0 p3=2 n=5 gold=0 gers+0 items+1`，
  推 `0x3394 out=13B`，弹「恭喜主人获得」（兔，品阶+4、等级 0）；DB 消耗
  10314..10318 各 1 并新增 20303×1，金币不变。截图
  `artifacts/b7_20261221/m30_compose_random_pick_20261221.jpg` /
  `m30_compose_random_ready_20261221.jpg` / `m30_compose_random_reward_20261221.jpg`。
- 其余子面板（魔镜 `PM_LayerMirrorMain` / 重生/alpha / 升星石 / 批量 / 涅槃 /
  阵型与训练师 Z 升级）仍待 arm64 原 UI 逐项补验；设备服 12381 与
  `build/libgame_fix28.so` 未触碰。
