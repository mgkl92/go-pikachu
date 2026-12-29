# M41 ItemManager 装备升/降装、强化、附魔、升星、升品、传奇锻造、完美精炼、传奇锻造进阶、神赐锻造、符文精炼升品、符文传奇锻造、粉色装备升品、符石吞噬、宝物精炼、装备退化、一键换装、装备兑换、技能宝石合成、技能宝石批量合成、飞机装备加载、专属装备升级、日常奖励面板、阵型装备洗炼、Alpha 巨化经验、Alpha 神装背包列表、Alpha 神装镶嵌芯片、Alpha 神装上装与 Alpha 神装芯片强化消耗（`0x2971` / `0x2973` / `0x297C` / `0x297E` / `0x29AB` / `0x299F` / `0x5B0F` / `0x2981` / `0x29AE` / `0x29A6` / `0x29B0` / `0x29B8` / `0x29A8` / `0x29B2` / `0x29B6` / `0x2992` / `0x2989` / `0x29A4` / `0x2990` / `0x29A2` / `0x5462` / `0x5471` / `0x5B09` / `0x27A0` / `0x2985` / `0x2AF9` / `0x2AFD` / `0x46B7` / `0x46B9` / `0x46BA` / `0x48C7` / `0x490D` / `0x4913` / `0x4915` / `0x4917`）

> 状态：**切片 1 升/降装 + 切片 2 单次强化 + 切片 3 一键强化 + 切片 4 精灵一键强化 + 切片 5 装备附魔 + 切片 6 粉色装备升星 + 切片 7 装备升品 + 切片 8 传奇锻造 + 切片 9 完美精炼 + 切片 10 传奇锻造进阶 + 切片 11 神赐锻造 + 切片 12 符文精炼升品 + 切片 13 符文传奇锻造 + 切片 14 粉色装备升品 + 切片 15 符石吞噬 + 切片 16 宝物精炼 + 切片 17 装备退化 + 切片 18 一键换装 + 切片 19 装备兑换 + 切片 20 技能宝石合成 + 切片 21 技能宝石批量合成 + 切片 22 飞机装备加载 + 切片 23 专属装备标记/升级 + 切片 24 日常奖励面板 + 切片 25 Z 纯晶升阶/精炼 + 切片 26 阵型装备洗炼 + 切片 30 Alpha 巨化经验 + 切片 31 Alpha 神装背包列表 + 切片 32 Alpha 神装镶嵌芯片 + 切片 33 Alpha 神装上装 + 切片 34 Alpha 神装芯片强化消耗均已完成协议级 + 持久化断言**；
> 切片 1 另完成 arm64 原 UI 验收（2026-12-21）。
> 切片 1 新增 schema v52（`item_equip` 表 + v51→v52 迁移补种），两条 STUB 改为真实 handler：
> `cs_item_down_equip 0x2971 → 0x2972`、`cs_item_up_equip 0x2973 → 0x2974`。
> 切片 2 新增 schema v62（`item_level` 表 + v61→v62 迁移），
> `cs_item_reinforce 0x297C → 0x297D` 改为真实 handler。
> 切片 3 无 schema 改动，`cs_item_max_reinforce 0x297E → 0x297F` 改为真实 handler。
> 切片 4 无 schema 改动，`cs_item_auto_max_reinforce_for_ger 0x29AB → 0x29AD`
> 改为真实 handler。
> 切片 5 新增 schema v63（`item_enchant` 表 + v62→v63 迁移），
> `cs_item_enchant 0x299F → 0x29A0` 改为真实 handler。
> 切片 6 新增 schema v64（`item_up_star` 表 + v63→v64 迁移），
> `cs_item_up_star 0x5B0F → 0x5B10` 改为真实 handler。
> 切片 7 新增 schema v65（`item_rank` 表 + v64→v65 迁移），
> `cs_item_up_rank 0x2981 → 0x2982` 改为真实 handler。
> 切片 8 无 schema 改动，`cs_item_make_legend 0x29AE → 0x29AF` 改为真实 handler。
> 切片 9 无 schema 改动，`cs_item_pft_uprank 0x29A6 → 0x29A7` 改为真实 handler。
> 切片 10 新增 schema v66（`item_legend` 表 + v65→v66 迁移），
> `cs_legend_uprank 0x29B0 → 0x29B1` 改为真实 handler。
> 切片 11 无 schema 改动（仅把 `item_rank` 持久化上限从 15 放宽到 100 以容纳
> 超凡/粉装 rank），`cs_item_god_forge 0x29B8 → 0x29B9` 改为真实 handler。
> 切片 12 新增 schema v67（`item_exp` 表 + v66→v67 迁移），
> `cs_item_stone_uprank 0x29A8 → 0x29A9` 改为真实 handler。
> 切片 13 无 schema 改动，`cs_item_stone_legend 0x29B2 → 0x29B3` 改为真实 handler。
> 切片 14 新增 schema v68（`item_rank_over_tim` 表 + v67→v68 迁移），
> `cs_item_up_rank_pink 0x29B6 → 0x29B7` 改为真实 handler。
> 切片 15 无 schema 改动，`cs_stone_eat 0x2992 → 0x2993` 改为真实 handler。
> 切片 16 无 schema 改动，`cs_item_eat 0x2989 → 0x298A` 改为真实 handler。
> 切片 17 无 schema 改动，`cs_item_down_rank 0x29A4 → 0x29A5` 改为真实 handler。
> 切片 18 无 schema 改动，`cs_item_auto_up_equip 0x2990 → 0x2991` 改为真实 handler。
> 切片 19 无 schema 改动，`cs_item_x_get 0x29A2 → 0x29A3` 改为真实 handler。
> 切片 20 无 schema 改动，`cs_diamond_combine 0x5462 → 0x5463` 改为真实 handler。
> 切片 21 无 schema 改动，`cs_diamond_batch_combine 0x5471 → 0x5472` 改为真实 handler。
> 切片 22 无 schema 改动，`cs_plane_item_equip 0x5B09 → 0x5B0A` 改为真实 handler。
> 切片 23 无 schema 改动，`cs_exclue_equip_flag 0x27A0 → 0x27A1` 与
> `cs_exclue_equip_levelup 0x2985 → 0x2986` 改为真实 handler。
> 切片 24 新增 schema v69（`role.daily_reward_claimed_day` / `daily_reward_generic_id` /
> `daily_reward_title_mask` + v68→v69 条件 ADD COLUMN 迁移），
> `cs_daily_get_list 0x2AF9 → 0x2AFA` 与 `cs_daily_draw 0x2AFD → 0x2AFE` 改为真实 handler。
> 切片 25 新增 schema v70（`item_z_attr` / `item_z_refine` 两表 + v69→v70 幂等 CREATE TABLE 迁移），
> `cs_zequip_advance 0x29C0 → 0x29C1`、`cs_zequip_refine_attr 0x29C2` 与 `cs_zequip_refine 0x29C4 → 0x29C3`、
> `cs_zequip_confirm_attr 0x29C5 → 0x29C6` 改为真实 handler（Z 纯晶 Type 95 拆行 + ItemData 属性行）。
> 切片 26 新增 schema v71（`item_formation_attr` / `item_formation_refine` 两表 + v70→v71 幂等 CREATE TABLE 迁移），
> `cs_formationequip_refine_attr 0x46B7` 与 `cs_formationequip_refine 0x46B9 → 0x46B8`、
> `cs_formationequip_confirm_attr 0x46BA → 0x46BB` 改为真实 handler（阵型宝石 Type 106 属性行 + 洗炼候选）。
> 切片 27 无 schema/代码改动，完成 `cs_item_compound 0x2987` / `cs_item_use_info 0x298D`
> 反编译/配表/入口取证并冻结（不写空 handler）；见 §32。
> 切片 28 无 schema 改动，新增 Alpha 精灵 `cs_alphaGer_bagList 0x48A9 → 0x48AB`、
> `cs_alphaGer_attr 0x48AD → 0x48AE`、`cs_alphaGer_up_fight 0x48B1 → 0x48B2`、
> `cs_alphaGer_down_fight 0x48B3 → 0x48B4` 四条真实 handler（复用 `role_formation`）；
> 见 §33。
> 切片 29 无 schema/代码改动，完成 `cs_alphaGer_level_up 0x48B5` 反编译/入口取证并冻结
> （静态 callers=0，客户端无请求构造点，应答仅写未消费字段；见 §34）。
> 切片 30 新增 schema v72（`ger.enormous_exp/enormous_level/enormous_skin` 三列 +
> v71→v72 条件 ADD COLUMN 迁移），`cs_alphaGer_up_enormous_exp 0x48C7 → 0x48C8`
> 改为真实 handler，并在成功时 pre-push `0x48B0` Alpha 更新与道具数量帧；见 §35。
> 切片 31 无 schema 改动，解析 `xml/item/item` 的 `<Attribute>` 行到
> `ItemProto::attributes`，新增 `cs_alphaEquip_bagList 0x490D → 0x4910` 真实 handler；
> 见 §36。
> 切片 32 新增 schema v73（`item_alpha_diamond` 表 + v72→v73 幂等 CREATE TABLE 迁移），
> 解析 `xml/diamond_choose` 的装备→芯片类型映射，新增
> `cs_alphaEquip_inlay_diamond 0x4913 → 0x4914` 真实 handler，`0x4910` 背包行输出
> 已镶嵌芯片并让镶嵌芯片继承装备 gerID/pos；见 §37。
> 切片 33 无 schema 改动，新增 `cs_alphaEquip_up_equip 0x4915 → 0x4916` 真实 handler，
> 复用 `item_equip` 并为神装 125..130（槽 `0x27..0x2c`）、AncientMyth 139
> （槽 `0x30..0x32`）与 EX 迷你 142（槽 `0x36..0x41`）提供 8 星模板校验、
> 换槽/替换、mode 2 明确拒绝与保存失败回滚；见 §38。
> 切片 34 无 schema 改动，解析 `xml/item/diamond_quality` 并新增
> `cs_alphaEquip_diamond_reinforce_cost 0x4917 → 0x491a` 只读 handler，返回材料 21225、
> 五档星级组与 1..9 级确定性消耗；见 §39。
> 当前断言基线：`vertical_slice` **535 PASS**、`persistence_check` **441 PASS**
> （含 phase 71 切片 1、phase 90 切片 2/3/4 五条、phase 91 切片 5 五条、
> phase 92 切片 6 四条、phase 93 切片 7 五条、phase 94 切片 8 三条、
> phase 95 切片 9 三条、phase 96 切片 10 三条、phase 97 切片 11 三条、
> phase 98 切片 12 四条、phase 99 切片 13 三条、phase 100 切片 14 五条、phase 101 切片 15 五条、phase 102 切片 16 五条、phase 103 切片 17 四条、phase 104 切片 18 三条、phase 105 切片 19 两条、phase 106 切片 20 三条、phase 107 切片 21 四条、phase 108 切片 22 两条、phase 109 切片 23 五条、phase 110 切片 24 七条、phase 111 切片 25 七条、phase 112 切片 26 六条、phase 113 切片 28 五条、phase 114 切片 30 四条、phase 115 切片 31 两条、phase 116 切片 32 三条、phase 117 切片 33 三条、phase 118 切片 34 两条）、
> `stub_report --no-log` **338 implemented / 918 stubs**；
> build / `--self-test` / ctest 1/1 全绿。

---

## 1. 目标与边界

**目标**：落地背包装备与精灵/训练师槽位的服务端状态：装备一件物品（覆盖旧槽位）、
卸下（清空槽位），并把槽位状态跨重启持久化，供 `sc_item_equip`、阵型宝石面板等
原 UI 使用。

**不包含**：
- 不做装备属性/战力计算，不校验物品类型是否允许放进某个槽位（客户端侧限制，
  服务端只做位置合法域与归属校验）；
- 切片 1 不实现强化/精炼/附魔/锻造/镶嵌/洗练等后续 ItemManager 命令（强化、附魔、
  升星、升品、传奇锻造、完美精炼与传奇锻造进阶已在切片 2–10 落地）；
- 物品消耗逻辑不改造（`Role::ConsumeItem` 归零时同步删除 `item_equip` / `item_level` /
  `item_enchant` / `item_up_star` 对应状态）；
- 不批量实施 B8 剩余 1001 条协议桩。

---

## 2. 反编译依据与线序

- `ItemManager::cs_item_down_equip @0x1d94600`：写 `u8 tag=0, u16 cmd=0x2971,
  u64 gerID, u8 pos`；调用前会先试 `PM_AlphaGerManager::cs_alphaEquip_down_equip_pos`。
- `ItemManager::sc_item_down_equip @0x1da9fc8`：读 `u8 status`；`status==1` 时继续读
  `u64 gerID`、`u8 pos`，遍历背包 ItemData 找 `getItemGerID()==gerID &&
  getItemPos()==pos` 的项，将其 `setItemGerID(0)`、`setItemPos(0)` 并
  `sendTheDataToArray(false)`；`gerID==1000` 走 `PM_TrainerData::getTrainerEquip/
  setTrainerEquip`。**回包第二个字段是 gerID 而不是 item id**（本轮真机发现）。
- `ItemManager::sc_item_up_equip @0x1daa9e0`：读 `u8 status`；`status==1` 后读
  `u64 gerID`、`u8 pos`、`u64 itemUID`，清除该槽旧装备并设置新装备的 gerID/pos；
  `gerID==1000` 同样走训练师装备分支。
- `ItemManager::sc_item_equip @0x1ca9a44`：读 `u16 count`，每行
  `WriteEquipRecord`，按 itemUID 找 ItemData 并设置 `ItemData+0x48` 的 ger/pos。
- `PM_DataHelper::isTrainerEquipByPos`：训练师装备合法位置为 `0x6f..0x72`、
  `0x79..0x7e`、`0x83..0x8e`；精灵装备位 `1..65`（`kMaxSpiritEquipPos=65`）。
- `TK_NodeItemUnit::onChangeClicked` → `cs_item_up_equip`；
  `onDownEquipClick` → `cs_item_down_equip(item->gerID, item->pos)`；
  `PM_NodeFormationEquipUnit::onButtonClick4/5` 是原阵型宝石面板的卸下/换装入口；
  `PM_NodeFormationTeamGer::onButtonClick2` 创建 `PM_LayerGeneralItemList`
  `(0x18,0x21,uid,gerID,teamIndex,0x1c,0)`，类型 `0x1c` 时明细面板为
  `PM_NodeFormationEquipUnit`，已装备项显示「卸下」按钮。

### 请求 / 响应

- `0x2971 cs_item_down_equip`：请求 `{u64 gerID, u8 pos}`；
  回复 `0x2972`：`{u8 status}`，`status==1` 再跟 `{u64 gerID, u8 pos}`。
- `0x2973 cs_item_up_equip`：请求 `{u64 gerID, u8 pos, u64 itemUID, u64 oldGerID}`；
  回复 `0x2974`：`{u8 status}`，`status==1` 再跟 `{u64 gerID, u8 pos, u64 itemUID}`。
- 状态码：`1 ok`、`2 no item`、`3 no ger`、`4 bad pos`、`5 save fail`；
  校验顺序：位置合法 → 精灵存在（训练师 1000 走位置表）→ 物品存在
  （down 按 `(gerID,pos)` 找到装备记录且该物品仍在背包）。

---

## 3. 服务端实现

- `include/pkq/domain.hpp`：`EquipRecord {item_id, ger_id, pos}`、
  `kTrainerEquipGerId=1000`、`Role::equips`（`item_id -> EquipRecord`）与
  `equips_dirty`。
- `src/domain.cpp`：`Role::ConsumeItem` 物品归零删除时同步 `equips.erase(item_id)`，
  并置脏标记，避免残留失效槽位。
- `include/pkq/world.hpp` / `src/world.cpp`：
  - 新增 `kScItemEquip=0x296D`、`kCmdItemDownEquip/ kScItemDownEquip`、
    `kCmdItemUpEquip/ kScItemUpEquip` 及五个状态码常量、`kMaxSpiritEquipPos=65`；
  - `WriteEquipList`/`PushEquips` 输出全量装备行（过滤已无物品或无对应精灵的行）；
  - `PushBagRefresh` 在 `0x296D` 后补推装备列表：`sc_item_bag` 会清空客户端所有
    `ItemData`，`0x296D` 是唯一重挂 `ItemData+0x48` 的帧；
  - `OnGerPosList` 不再硬编码“首发精灵+阵型宝石”，按 `role.equips` 枚举首发精灵
    全部装备；
  - `OnItemEquip` 用 `WriteEquipList` 回答任意当前装备；
  - `OnItemUpEquip` / `OnItemDownEquip` 完整校验、更新内存、`SaveRole` 落库，失败
    回滚内存并回状态码 5；
  - `CreateRole` / `EnsureStarterInventory` 为有精灵的角色种下初始阵型宝石 3503@pos33
    并落库（保持旧 MVP 行为）。

---

## 4. 持久化

- **schema v51→v52**：`src/repository.cpp` `kSchemaVersion=52`，新建
  `item_equip(role_id,item_id,ger_id,pos)`，主键 `(role_id,item_id)`，
  唯一约束 `UNIQUE(role_id,ger_id,pos)`（保证同一槽位只有一件）。
- v51 既有库迁移：把同时拥有物品 3503 且有精灵的角色补种
  `(role_id, 3503, 第一只精灵 id, 33)`，旧角色登录后宝石仍在阵型槽。
- `LoadEquips` 读回并清理失效行（物品不存在/精灵不存在/非法值），有清理则置脏；
  `SaveEquips` 在 `SaveRole` 事务内先清失效行，再全表重写当前角色装备。
- `Reset`/其它存档路径不变；无额外 schema 改动。
- 断言：`persistence_check.py` phase 71 五条（总数净 +4，原有 v50→v51 迁移步骤扩展为 v50→v52）：
  1. down 在 SIGKILL 前清槽；
  2. SIGKILL 后槽保持为空、背包仍可找到宝石，随后 up_equip 重新装备并落库；
  3. 第二次 SIGKILL 后装备与 `item_equip` 行保持；
  4. v50→v52 迁移改造断言（新表 `item_equip` 存在、旧 `homeland` 行不变）；
  5. v51→v52 新增迁移断言（新表存在、3503@33 补种且旧角色/物品保留）。

---

## 5. 测试

- `tools/vertical_slice.py`：
  - 新增 M41 常量 `CMD_ITEM_DOWN_EQUIP/SC_ITEM_DOWN_EQUIP`、
    `CMD_ITEM_UP_EQUIP/SC_ITEM_UP_EQUIP` 与 helper `item_equips/item_up_equip/
    item_down_equip`；
  - 在 M40 断言后新增 M41 断言：读取首发精灵 `ger_id`（注意
    `cs_ger_info` 是 `u16 a, u16 b, u16 count` 后才跟记录，必须跳过三个 u16），
    初始装备为 `3503@pos33`，坏位置回 2、正常 down 回 `gerID+pos=33` 且列表清空，
    up 缺物品回 2、坏精灵回 3、坏位置回 4、正常 up 回 `gerID/33/3503` 并恢复持久化行；
  - 同库重启后 `vs1` / `vs2` 均 **409 PASS**（注意双账号前 6 位需不同，否则
    公会名截断碰撞会导致与 M41 无关的膜拜用例失败）。
- `tools/persistence_check.py`：**259 PASS**（M41 净 +4；phase 71 五条，`SCHEMA_VERSION=52`）。
- `python3 tools/stub_report.py --no-log`：
  **249 implemented / 1007 stubs**（本轮 +2 implemented / −2 stubs）。

---

## 6. arm64 原 UI 验收

- 2026-12-21 使用 AVD `pkq` + `build/libgame_fix28.so` + `/tmp/pkq_b7.db` 副本
  `/tmp/pkq_m41_ui.db` 启动服务（原库 `/tmp/pkq_b7.db` 在恢复前未改；验收后已用
  新二进制重启 12381 并完成 v51→v52 迁移），`m5_launch.sh` 冷启动
  `M5 PASS (error get=0)`。
- **装备升装 `0x2973` 原 UI 实收**：主城 → 队伍 → 角色装备页，点槽位
  `(84,542)`（pos 4，精灵装备）打开原 `PM_LayerGeneralItemList`（类型 1，
  `TK_NodeItemUnit` 面板），列表含 `10316 牧神的山羊角`；点「换 装」
  `(901,1941)` 后服务端日志
  `[world] item up_equip role=1 ger=1 pos=4 item=10316 old_ger=0 status=1`，
  `0x2973 in=25B -> 0x2974 out=18B`；DB `item_equip` 同时保留 `10316@4` 与
  `3503@33`，界面显示「已被妙蛙种子 +5 装备」，截图
  `artifacts/m41_formation_equip_20261221.png`。
- **卸装 `0x2971` 原 UI 实收（含本轮修复）**：
  - 入口：主城 → 队伍 `(94,2119)` → 布阵 `(1029,271)` 打开
    `PM_LayerFormationTeam`；点首发精灵的阵型宝石槽 `(132,808)` 打开原
    `选择阵型宝石` 列表；
  - 测试副本里 `阵型宝石` 属于 Type106（`xml/item/item` 中 `14101 火魂石LV.1`），
    而旧 MVP 的 3503 是 Type65 技能宝石（原 UI 的 `阵型宝石` 分支只筛 Type106，
    不会显示 3503）；因此验收副本给 role1 种入 `14101`（`item` 与
    `item_equip(1,14101,1,33)`），这属于**测试夹具预置**，不是产品逻辑；
  - 首次点击 `PM_NodeFormationEquipUnit` 的「卸下」按钮 `(953,1844)` 时，服务端
    日志为 `item down_equip role=1 ger=1 pos=33 item=14101 status=1`、DB 行已删，
    但客户端槽位仍显示宝石：排查 `sc_item_down_equip @0x1da9fc8` 发现回包第二个
    u64 被当成 **gerID** 去匹配 `ItemData::getItemGerID()`，而服务端误发了
    `item_id=14101`；随后修正为回显 `gerID`，并同步改断言期望；
  - 重建重启后重跑同一原 UI 路径：`0x2971 in=9B -> 0x2972 out=10B`
    （`item down_equip role=1 ger=1 pos=33 item=14101 status=1`），DB
    `item_equip` 只剩 `10316@4`，客户端槽位变回 `+`、阵型效果从
    `有效星级:1 / 1/4` 更新为 `有效星级:0 / 0/4`；截图
    `artifacts/m41_gem_down_before_20261221.png`（卸下前列表「卸下」按钮可见）与
    `artifacts/m41_gem_down_after_20261221.png`（卸下后槽位空、有效星级 0）。
- 验收后已停止测试库服务并恢复 12381 原服务与 `/tmp/pkq_b7.db`
  （启动时日志 `[db] schema at version 52 (was 51)`）。

---

## 7. 切片 2：装备强化（`cs_item_reinforce 0x297C` → `sc_item_reinforce 0x297D`）

**范围**：Level up 装备强化协议、消耗计算、等级上限、持久化与背包等级回读。
请求 `{u64 itemUID, u64 gerID}`；成功回包 `{u8 status=1, u64 itemUID, u16 newLevel}`
并推 `0x277D/0x277F/0x27C3`（`PushCurrency`）。失败只回 `u8 status`。

- **反编译依据**：
  - `ItemManager::sc_item_reinforce @0x1dabaf0` 读 `u8 status`；`==1` 继续读 `u64 uid`、
    `u16 level` 并写入 `getEnhanceLevelList`；等级落在 `ItemData+0x2a`，由
    `ItemData::ReadFromItemSteam` 的第二个 u16 输出。
  - `PM_NodeEquipmentTrainLevelup::onClickEnhance`：角色等级 `<601` 时要求
    `itemLevel < roleLevel`，否则（`>=601`）要求 `itemLevel <=599`；
    `PM_NodeEquipmentTrainRoleItemUpdate::onClickEnhance`（训练师装备）要求
    `itemLevel <=299` 且 `itemLevel < roleLevel`。两处最后都发 `cs_item_reinforce(uid, gerID)`。
  - `ItemManager::getEnhanceItemCostByUID @0x1da64c0`：按类型选等级表
    （普通色 `enhance_level_cost(_pink)`；Type 61/62/108..111 走 `accelerate_consume(_pink)`），
    再乘 `itemtype.EnhanceCostRatio`、`enhance_star_ratio.EnhanceCostRatio` 以及
    Type 61/62/108..111 的 `bg_speed_equip.levelrate`（缺省 1.0），最终截断取整；
    普通装备用 `getCurrency(2)=金币`，Type 61/62/108..111 用 `getCurrency(3)=徽章`。
  - `PM_NodeEquipmentTrainRoleItemUpdate::onRefreshCost`：`gerID==1000` 的训练师装备
    直接读 `enhance_trianer_level_cost(_pink)`，不再乘比例，扣 `getCurrency(3)=徽章`。
  - 状态码按 `xml/description/enhance_item_result`：1 成功、2 银两不足、
    3 装备等级 ≥ 角色等级、4 装备不存在、5 未知错误。

- **服务端实现**：
  - `include/pkq/domain.hpp` / `src/domain.cpp`：`kMaxItemReinforceLevel=600`，
    `Role::item_levels` (`item_id -> u16`)、`item_levels_dirty`、`ItemLevel(item_id)`
    （缺省 1）与 `SetItemLevel()`；`ConsumeItem` 清空物品时同步删等级。
  - `include/pkq/catalog.hpp` / `src/catalog.cpp`：解析 `enhance_level_cost(_pink)`、
    `enhance_trianer_level_cost(_pink)`、`accelerate_consume(_pink)`、`itemtype`（全部
    带 `EnhanceCostRatio` 类型）、`enhance_star_ratio`、`xml/item/super_equip`
    （粉色装备集合）与 `xml/item/bg_speed_equip`（levelrate），并实现
    `ItemEnhanceCost(item_id,type,star,level,trainer)` 返回 `{cost,currency}`。
  - `src/world.cpp`：`OnItemReinforce` 校验 item 存在/可算费/货币充足/等级上限，
    扣费并 `SetItemLevel`；`SaveRole` 失败回滚金币/徽章与等级 dirty 状态；
    `WriteItemRecord` 输出 `ItemLevel(item_id)`，`WriteItemBag` 传入 Role。
  - 校验顺序：itemUID 合法 → 物品存在 → 等级上限（`old >= min(hard_cap, role.level)`，
    hard_cap 普通 600 / 训练师 300）→ 算费有效 → 货币充足 → 落库。

- **持久化**：schema **v62**，`item_level(role_id,item_id,level)` PK `(role_id,item_id)`；
  level=1 不存行。`LoadItemLevels` 跳过非法/无物品/level≤1 行并标脏；
  `SaveItemLevels` 在 `SaveRole` 事务内 DELETE+INSERT；迁移 v61→v62 幂等建表，无补种。
  断言 `persistence_check.py` phase 90：v61 库迁移、普通/宝石/训练师三支费用
  （13 金币 / 30 徽章 / 52 徽章）、上限状态 3、缺物品状态 4、SIGKILL 后背包等级与
  `item_level` 行保留。

## 8. 切片 3：一键强化（`cs_item_max_reinforce 0x297E` → `sc_item_max_reinforce 0x297F`）

- **请求 / 响应**：请求 `{u64 itemUID, u64 gerID}`。成功回 `{u8 status=1, u64 itemUID,
  u16 count, count x u16 cumulativeNewLevel}` 并推 `PushCurrency`；失败只回 `u8 status`
  （2 货币不足、3 已达等级上限、4 装备不存在、5 未知错误）。
- **语义**：服务端按 `cs_item_reinforce` 同一套费用/货币/上限规则从当前等级逐级
  尝试，直到 `min(角色等级, 普通 600 / 训练师 300)` 或下一级货币不足；每升一级把
  累计后的新等级追加到列表。`ItemManager::sc_item_max_reinforce @0x1dabd70` 读取
  `count` 个 u16 后从后往前做差分并减去当前等级，把列表还原为每级增量，最终把物品
  等级设成最后一个累计等级；因此列表必须是 `[old+1, old+2, ..., final]`，不能发增量。
- **实现**：`World::OnItemMaxReinforce` 一次求和并只做一次 `SaveRole`；失败回滚
  金币/徽章与 `item_level` dirty 状态。无 schema 改动，复用 `item_level`。
- **测试**：`vertical_slice.py` 验证列表顺序、最终背包等级、二次请求状态 3；
  `persistence_check.py` phase 90 扩展两条：角色等级 5 时 10101 从 2 升到 5，
  返回 `[3,4,5]`、扣 158 金币（29+51+78），且 SIGKILL 后等级与金币保留。

## 9. 切片 4：精灵一键强化（`cs_item_auto_max_reinforce_for_ger 0x29AB` → `0x29AD`）

- **反编译依据**：
  - `PM_LayerAllItemEnhance::cs_item_auto_max_reinforce_for_ger` 遍历 6 个装备槽并调用
    `ItemManager::cs_item_auto_max_reinforce_for_ger(gerUID, bool)`；`PM_LayerAllItemEnhance::
    init(param)` 中 `this+0x268!=0` 是精灵装备层，发 `gerUID + mode=1`（`false`）；
    `param==0` 是训练师装备层，发 `gerUID + mode=2`（`true`），实际 `gerID=1000`。
  - `ItemManager::cs_item_auto_max_reinforce_for_ger @0x1d95048` 写
    `u16 0x29AB + u64 gerID + u8 mode`，并把请求对象期望回包设为 `0x29AD`（非 +1，
    因此 `ResponseCommandFor` 显式映射 `0x29AB → 0x29AD`）。
  - `ItemManager::sc_item_auto_max_reinforce_for_ger @0x1daba34` 读
    `{u64, u8, u16 count}`，随后按 `ItemReinforeResult::init @0x1dab634` 读每行
    `{u64 equipID, u16 equipTypeID, u8 result, u16 count, count x u16 increment}`；
    `init` 从最后一个增量向前累加到当前等级，并 `sendTheDataToArray` 刷新背包。
    `PM_LayerAllItemEnhance::sc_item_auto_max_reinforce_for_ger` 对 `result==1` 或非空增量
    列表展示成功，其余按 2/3/4/5 展示失败结果。

- **服务端实现**：
  - `AutoMaxReinforceRun ApplyAutoMaxReinforce(...)` 复用 `ItemEnhanceCost` 的逐级报价，
    对单件已装备物品从当前等级累加到 `min(角色等级, 普通 600 / 训练师 300)` 或下一级
    货币不足；`mode==2 || gerID==1000` 走训练师分支，其余（mode 1）要求精灵存在。
  - `OnItemAutoMaxReinforceForGer` 按 `(pos,item_id)` 顺序处理目标精灵或训练师 1000 的
    全部已装备物品，逐件扣费/设等级，成功行 `result=1` 且输出 `count=new-old` 个值为
    `1` 的增量（逆序累加后仍等于 `newLevel`）；对不可升级/余额不足行输出 2/3/5。
    全部行处理完只做一次 `SaveRole`；失败回滚钱包、`item_levels` 与 dirty 标记并清空行。
    `equipTypeID` 填物品模板 id（当前 MVP uid==item_id）。有实际扣费时 `PushCurrency`。
  - 非法 mode/未知精灵回 `{u64 请求 gerID, u8 5, u16 0}`。

- **测试**：
  - `vertical_slice.py`：未知精灵回状态 5 空行；对 `owner_ger` 发 mode 1 只处理已装备的
    3503，从 1 升到 `min(600,角色等级)=5`，回单行
    `{uid:3503,type_id:3503,result:1,increments:[1,1,1,1]}` 并扣 1021 金币。
  - `persistence_check.py` phase 90：角色等级 5、15201 已升到 2 级后装入训练师槽
    `pos=111`，发 mode 2；118 徽章只能负担 114 徽章的一步，15201 升到 3 级、行增量 `[1]`、
    余额剩 4 徽章；SIGKILL 后等级、`item_level` 行、训练师装备与钱包全部保留。

## 10. 切片 5：装备附魔（`cs_item_enchant 0x299F` → `0x29A0`）

- **反编译依据**：
  - `ItemManager::cs_item_enchant @0x1d95d2c` 写
    `u16 0x299F + u8 selectEnchantType + u64 gerID + u64 itemUID`，请求对象期望回包
    `0x29A0`（普通 +1，`ResponseCommandFor` 仍显式登记）。
  - `ItemManager::sc_item_enchant @0x1da8e9c` 成功状态 1 后按顺序读
    `u64 itemUID, u16 itemID, u16 itemLevel, u8 itemRank, u64 gerID, u8 pos, u32 rankOverTim,
    u32 exp, u8 enchantType, u8 enchantLevel` 并写回 `ItemData+0x28/+0x2a/+0x2c/+0x38/+0x48/+0x4c/+0x5c/+0x60/+0x61`；
    状态 2..7 分别映射 lang 60000058..60000063（道具/装备不存在、类型非法、等级已满、
    消耗不足、不能附魔的道具、角色等级不足）。
  - `PM_EnchantManage::getEnchantStoneUidByEnchantType @0x137f488` 按选择类型返回键石：
    1 水→7010、2 炎→7030、3 草→7020、4 雷→7070、5 飞行→7040、6 格斗→7080、
    7 超能→7060、8 岩石→7050；`getEnchantAddTypeByEquipType @0x137f438` 允许的装备
    Type 为 1/2/33/34/35/36（其余回 0，对应 60000062）。
  - `PM_EnchantMain::updateDescription`：已附魔装备改选其它类型时预览按 1 级并覆盖旧
    附魔（`function_rule` functionType 117 同述）；同类型则按 `当前等级+1` 查消耗。
  - `xml/item/EnchantConsume` 1..20 级：金币 20007 = 10000000×等级、徽章 20006 =
    10000×等级、所选键石 `counsumeStoneNum`=1（1..5 级）/2（6..10 级）/3（11..15 级）/
    4（16..20 级）；`xml/functions` type 117 开放等级 150。
- **服务端实现**：
  - `Catalog` 解析 `xml/item/EnchantConsume`（`FindEnchantConsume(level)`）；
    `WriteItemRecord`/`WriteEquipRecord` 输出 `ItemData+0x60/+0x61` 的真实附魔
    type/level。
  - `OnItemEnchant` 校验顺序：物品存在→类型合法→装备类型可附魔→角色≥150→同类型上限
    20（4）→按目标等级读取消耗并检查钱包/键石（5）。不同类型覆盖时目标等级归 1，
    不消耗旧附魔；同类型递增。成功扣金币/徽章/键石、`Role::SetItemEnchant` 并
    `SaveRole`（失败回滚钱包/材料/dirty），应答完整 `sc_item_enchant` 记录并推钱包与
    装备列表；`gerID`/`pos` 优先取装备状态。
  - schema v63 新增 `item_enchant(role_id,item_id,enchant_type,enchant_level)`
    PK `(role_id,item_id)`；`LoadItemEnchants`/`SaveItemEnchants` 与 `SaveRole` 同事务，
    `Role::ConsumeItem` 归零时同步清除。
- **测试**：
  - `vertical_slice.py`（新增 1 条）：验证缺失物品 2、类型非法 3、训练师装备 15201
    不受支持 6、Type-33 翅膀 10304 在角色 1 级被 7 拒绝，金币与背包附魔字节不变；
    另修复扭蛋钻石耗尽用例未继续用单抽清理余量导致原基线 1 条误报。
  - `persistence_check.py` phase 91（5 条）：v62→v63 迁移与 `item_enchant` 列校验；
    150 级角色水附魔 7010 从 0→1→2（扣 10m/10k 与 20m/20k 金币/徽章及各 1 键石）；
    改选雷附魔 7070 覆盖并回到 1 级（扣 10m/10k + 1 键石）；缺键石回 5 不扣费；
    数据库行、SIGKILL 后 4/1 保留；将行置 20 级后同类型回 4、改火附魔 7030 覆盖回 1 级；
    最终 SIGKILL 后仍为 type2 level1。

## 11. 切片 6：粉色装备升星（`cs_item_up_star 0x5B0F` → `0x5B10`）

- **反编译依据**：
  - `ItemManager::cs_item_up_star @0x1d97b30` 写
    `u16 0x5B0F + u64 itemUID`（请求对象期望回包 `0x5B10`，普通 +1），调用方为
    `PM_NodePinkEquipmentTrainUpStar::onControlButton1`。
  - `ItemManager::sc_item_up_star @0x1d9cbac` 先读 `u8 status`：`0` 成功时继续读
    `u64 itemUID + u16 upStar` 并写回 `ItemData+0x64`；`4` 时弹 `60000008`（道具不足）。
    客户端只处理 0 与 4 两个状态，因此服务端把缺失物品/非升星物品/满级/材料不足
    全部回 `4`（不构造未取证状态码）。
  - `PM_DataHelper::getUpStarConfigID @0x13524e0` = `xml/pink_equip_starup_idmap`
    的 `tableid * 100 + level`；`PM_NodePinkEquipmentTrainUpStar::onResetWnd`、
    `PM_NodeEquipMentTrainButton::isCanUpStar`、`PM_DataHelper::isItemMaxUpStar`
    都以目标行 `cost_item == 0` 判定满级。
  - `xml/pink_equip_starup_idmap` 覆盖 222 件粉色装备（Star 7 / SubStar 1 或 2 /
    Type 1、2、33..36）映射 tableid 1..36；`xml/pink_equip_starup` 共 1296 行
    （level 0..35，`tableid*100+level`），1..35 级固定消耗 `cost_item=20425`
    （极光星尘），`cost_num` 按等级 135/165/195/220/275/…/835；level 0 的
    `cost_item` 为 0、level 36 无行，故上限 35。`SubStar=2` 专享装备继续以
    `upStar=999` 展示/起算，目标行不存在因而拒绝升星。
- **服务端实现**：
  - `Catalog` 解析上述两张 TSV，`FindPinkUpStarCost(item_id, target_level)` 返回
    目标级消耗；idmap 缺失、行缺失或 `cost_item==0` 返回 `nullptr`。
  - `OnItemUpStar` 校验物品存在与目标级消耗，扣对应数量 20425，调用
    `Role::SetItemUpStar` 并 `SaveRole`（失败回滚星尘数量与 up-star dirty）；
    成功回 `{u8 0, u64 itemUID, u16 newUpStar}` 并 `PushItemCounts` 更新星尘堆。
  - `WriteItemRecord` / `WriteEquipRecord` 输出 `ItemData+0x64` 真实 up-star
    （无存储行时 `SubStar==2` 仍输出 999）。
  - schema v64 新增 `item_up_star(role_id,item_id,up_star)` PK
    `(role_id,item_id)`；`LoadItemUpStars`/`SaveItemUpStars` 与 `SaveRole` 同事务，
    `ConsumeItem` 归零与膜拜装备消耗同步清除。
- **测试**：
  - `vertical_slice.py`（新增 1 条）：缺失 uid 999999 与非升星物品 10101 回 4；
    10801 从 0→1 扣 135 星尘（300→165）、1→2 扣 165 星尘（→0），背包
    `ItemData+0x64` 分别为 1、2；星尘耗尽后再请求回 4 且 up-star 保持 2。
  - `persistence_check.py` phase 92（4 条）：v63→v64 迁移与 `item_up_star` 列校验；
    10801 升 1 级扣 135 星尘且无钱包变化；升 2 级扣 165 星尘、耗尽后拒绝；SIGKILL
    后 up-star 2 与空星尘保留；把行置 35 级后请求回 4 且 100 星尘不扣，最终 SIGKILL
    后仍为 35 级与 100 星尘。

## 12. 切片 7：装备升品（`cs_item_up_rank 0x2981` → `0x2982`）

- **反编译依据**：
  - `ItemManager::cs_item_up_rank @0x1d954ec` 写
    `u16 0x2981 + u64 itemUID + u64 costUID + u64 itemGerID + u64 costGerID`，
    调用方为 `PM_NodeEquipmentTrainEnhance::onCommit @0x1ac0bd0` 与
    `PM_NodeEquipmentTrainRoleItemEnhance::onCommit @0x1ae6d9c`；请求对象期望回包
    `0x2982`（`ResponseCommandFor` 仍显式登记）。
  - `ItemManager::sc_item_up_rank @0x1dae5f4` 先读 `u8 status`：`1` 成功时按顺序读
    `u64 itemUID, u64 costUID, u16 itemLevel, u8 newRank`，从背包移除 costUID
    （已装备则先 `equipDownByItemUID`），再找到 itemUID 并写回 `ItemData+0x2a/+0x2c`。
    状态 2..10 对应 `0x23eebb8..0x23eece8`：2 已达到最高品阶、3 主道具不存在、
    4 材料道具不存在、5 不同道具不能吞噬、6 金币不足、7 非装备不能升品、
    8 未知错误、9 徽章不足、10 完美精炼过的装备不能当作材料。
  - `PM_NodeEquipmentTrainEnhance::getCostItem @0x1ad2830`：材料须与主道具同 Type、
    同 Star、未装备、非粉色装备、材料 rank `< 0xb`；`PM_NodeEquipmentTrainRoleItemEnhance::getCostItem @0x01aec468`
    对训练师装备额外要求模板 Name 相同（因此实际只能吞同名副本）。
  - `resetCost @0x1ac2be0` / `onResetWnd`：新 rank = `min(10, targetRank + materialRank + 1)`，
    费用 = `cost(star,newRank) - cost(star,targetRank) - cost(star,materialRank)`；
    `PM_NodeEquipMentTrainButton::isRoleEquipCanEnhance @0x15be5a0` 以
    `getItemRank() < 10` 为可升品门槛。普通装备用 `xml/item/item_rank`（coin/金币）；
    训练师装备用 `xml/item/trainer_item_rank`（reputation/徽章）；Type 61/62/108..111
    用 `xml/item/accelerate_rank`（表格与 trainer 字节一致，reputation/徽章）。
  - `ItemManager::sc_item_update_rank` 读 `{u64 uid, u8 rank, u32 rankOverTim}` 并写
    `ItemData+0x2c/+0x4c`；`sc_item_up_rank` 成功后按新 record 刷新。
- **服务端实现**：
  - `Catalog` 解析三张表为 `item_rank_costs_` / `trainer_rank_costs_` /
    `accelerate_rank_costs_`，提供 `ItemUpRankCost(trainer, special_type, star, quality)`。
  - `OnItemUpRank` 校验顺序：主道具存在（3）→目标为装备类型（7）→rank < 10（2）→
    材料存在（4；同 itemID 需 stack count >= 2）→同 Type/Star（训练师另需同 Name）
    且材料非粉色（5）→材料 rank <= 10（10）→按表算费并检查金币（6）/徽章（9）。
    成功扣费、消耗材料（同 itemID 用 stack 数量并回 costUID=0 + `PushItemCounts`）、
    `SetItemRank`、`SaveRole`（失败回滚数量、rank map dirty 与钱包），应答
    `{u8 1, u64 itemUID, u64 costUID, u16 itemLevel, u8 newRank}` 并
    `PushCurrency`/`PushEquips`。
  - `WriteItemRecord` 新增 rank 参数，`WriteItemRecord`/`WriteEquipRecord` 输出
    `ItemData+0x2c` 的真实 rank（切片 14 修正：无存储行时不再为 SubStar==2 输出 100，黑金装备由 `cs_item_up_rank_pink` 从 0 精炼至 30）。
  - schema v65 新增 `item_rank(role_id,item_id,item_rank)` PK `(role_id,item_id)`；
    `LoadItemRanks`/`SaveItemRanks` 与 `SaveRole` 同事务，`ConsumeItem` 与
    膜拜装备消耗同步清理。
- **测试**：
  - `vertical_slice.py`（新增 1 条）：缺失目标 3、缺失材料 4、不同装备 5、非装备 7；
    训练师 6007 同副本升到 rank 1 扣 1322 徽章；普通 10407+10413 升 rank 1 扣 4054 金币，
    再用 rank1 的 10407 把 10401 升到 rank 2 扣 12164 金币，背包与 rank map 同步。
  - `persistence_check.py` phase 93（5 条）：v64→v65 迁移与 `item_rank` 列校验；
    3/4/5/7 拒绝 + 训练师/普通升 rank 1；rank1 材料链升 rank 2 且材料行消失；
    SIGKILL 保留；植入 rank10/rank11 并把钱包清零后验证 2/10/6/9 拒绝且无任何消耗，
    最终 SIGKILL 保留全部行与零钱包。

## 13. 切片 8：传奇装备锻造（`cs_item_make_legend 0x29AE` → `0x29AF`）

- **反编译依据**：
  - `ItemManager::cs_item_make_legend @0x1c95324` 写
    `u16 0x29AE + u64 itemUID + u64 itemGerID`；请求对象期望回包 `0x29AF`
    （普通 +1，`frame.hpp` 显式登记）。
  - `ItemManager::sc_item_make_legend @0x1ca4078` 先读 `u8 status`：`1` 成功时继续读
    `u64 itemUID + u16 newItemID`，`getItemDataByUID` 后 `setItemID`（写
    `ItemData+0x28`）；其余分支对应 `0x23ee700..` 文案：2 `失败,没找到主道具`、
    3 `失败,消耗材料不满足条件`、4 `失败,主材料不满足打造传奇条件`、
    5 `失败,已经是传奇`、6 `锻造材料不足`。
  - `PM_NodeEquipmentTrainLayerLegendMain::selectLegendCost @0x1ad59f8` 只列出
    `getItemRank() > 9` 的粉色装备；`PM_LegendManager::initLegendConsumeXml` 从
    `xml/legendary` 按 `typeID` 读 `<consume itemId num/>`；
    `xml/description/legendary_item` 正向行 `item -> legitem`（`costtype=1/2/5`）
    与反向行 `costtype=-1`；`xml/item/legendary_item` 的 `<transformpink>`
    10769..10786 白名单只用于校验目标 id；客户端 `initWnd` 把材料
    20006/20007/20008 当钱包（徽章/金币/钻石），其余计入背包堆叠。
  - 配表：`xml/description/legendary_item` 36 行。type1：10719..10724 →
    10769..10774，消耗 32027/32028/32029/32030 各 200；type2：10725..10730 →
    10775..10780，消耗 32031..32034 各 200；type5：10750..10755 → 10781..10786，
    消耗 32096..32099 各 200；反向 18 行 `costtype=-1`。
- **服务端实现**：
  - `Catalog` 解析 `xml/description/legendary_item` 为 `legendary_transforms_`、
    `xml/legendary` 为 `legendary_consumes_`，提供 `FindLegendaryTransform` /
    `FindLegendaryConsumes`；本切片无 schema 改动，沿用 v65。
  - `OnItemMakeLegend` 校验：主道具不存在/非法 uid → 2；无正向转换或
    `EffectiveItemRank < 10` → 4；`costtype < 0`（反向行）→ 5；消耗表缺失/不合法
    → 3；钱包或背包堆叠不足 → 6。成功后扣 20006/20007/20008 钱包与各材料堆叠（多行
    同 id 合并），把背包堆叠的 `item_id` 从旧 id 改为新 id，并同步重键
    `item_ranks` / `item_levels` / `item_enchants` / `item_up_stars` /
    `item_equips`（保留 ger/pos；若新 id 已存在则合并 stack 并清理旧状态），一次
    `SaveRole` 失败则全量回滚。成功应答 `{u8 1, u64 oldUID, u16 newItemID}` 并
    `PushCurrency` + `PushBagRefresh`。
  - 复用现有 `item_rank` / `item_equip` 持久化，无新表/迁移。
- **测试**：
  - `vertical_slice.py`（新增 2 条）：缺失/非主/低 rank/已传奇/缺材料回 2/4/4/5/6
    且不消耗材料或旧 id；4 次同 id 升品把 10719 推到 rank 10（0→1→3→7→10，
    扣 20,780,452 金币），装备后锻造成功（4×200 材料消失、10719 → 10769、
    `item_ranks`/`item_equip` 迁移，再锻造回 5）。
  - `persistence_check.py` phase 94（3 条）：预置 10719 rank 10 + `item_equip` 行，
    验证 2/4/5/6 拒绝不扣材料不移行；补齐 32030 后锻造成功并迁移 bag/rank/equip 行；
    SIGKILL 后 10769/rank 10/装备行保留且再次锻造回 5，schema 仍为 v65。

## 14. 切片 9：完美精炼（`cs_item_pft_uprank 0x29A6` → `0x29A7`）

- **反编译依据**：
  - `ItemManager::cs_item_pft_uprank @0x1ca3eb8` 写 `u16 0x29A6 + u64 itemUID +
    u64 itemGerID + u16 count + count x u64 materialUID`；请求对象期望回包
    `0x29A7`（普通 +1，`frame.hpp` 显式登记）。
  - `ItemManager::sc_item_pft_uprank @0x1cadf00` 先读 `u8 status`：`1` 成功时按顺序读
    `u8 newRank, u64 itemUID, u16 count, count x u16 materialID`；先按 materialID
    逐个 `removeItemByUID`（已装备先 `equipDownByItemUID`），再把 main 的
    `ItemData+0x2c` itemRank 设为 newRank。状态 2..8 对应 `0x23eeac0..0x23eeb60`：
    2 没找到主道具、3 没找打材料道具、4 材料道具已经升品、5 完美精炼已满级、
    6 完美精炼材料不足、7 不满足升品条件、8 该道具已无法继续升品。
  - `PM_PerfectEnhanceManager::initPerfectEnhanceXml @0x1c7a818` 读
    `xml/item/rank_item_perfect`：36 个 `<Item Id>`（10719..10730、10750..10755、
    10769..10786），每个 5 个普通 stage（rank 1..5，`<consume coin rankstone item/>`）
    与可选传奇 stage（`legendary=101..105`，`phyitem1..5`/`magitem1..5`，归
    `cs_legend_uprank 0x29B0`）。普通 stage 的 `rankstone` 是物品 20044 进阶石数量，
    `item` 是材料件数（1..5）。
  - `PM_NodeEquipmentTrainPerfectEnhanceMain::onResetWnd @0x1acaa68` /
    `PM_NodeEquipMentTrainButton::isEquipCanPerfectEnhance @0x15bc028`：主装备
    `itemRank >= 10`，stage key = `itemRank - 9`，成功后 newRank = `itemRank + 1`
    （10→15，共 5 阶段；`ItemData+0x2c` 存 11..15）；材料须 `ItemData::getItemRank()==0`
    且未使用（`getUsed()==false`）。当前物品在 `xml/description/legendary_item`
    的 `costtype >= 0` 时材料是同 id 副本，反向行 `costtype=-1` 时材料是 `legitem`
    （例如传奇 10769 消耗前体 10719）。
- **服务端实现**：
  - `Catalog` 解析 `xml/item/rank_item_perfect` 的普通 stage 为
    `perfect_enhance_steps_[item_id]`（rank/coin/rankstone/material_count），提供
    `FindPerfectEnhanceStep` 与 `PerfectEnhanceStepCount`；本切片无 schema 改动，
    itemRank 复用 v65 `item_rank`（允许 1..15）。
  - `OnItemPftUpRank` 校验：主道具不存在 → 2；物品不在表/无普通 stage → 8；
    rank < 10 → 7；rank >= 15 或 stage 缺失且越界 → 5；逐项校验材料 UID 不存在 → 3、
    材料 rank != 0 → 4、材料 id 不符/已装备 → 7；材料数量不足/金币或 20044 不足 → 6；
    数量多于配置 → 7。成功后扣 `role->gold`、20044、材料副本（同 id 副本直接扣 stack，
    保留主道具 1 份），`SetItemRank(itemRank+1)` 并 `SaveRole`（失败全量回滚）；
    应答 `{u8 1, u8 newRank, u64 itemUID, u16 count, count x u16 materialID}`
    并 `PushCurrency` + `PushBagRefresh`。MVP 背包按 itemID 堆叠，若材料 UID 与主
    UID 相同（前体同 id 精炼）则应答材料列表跳过该 UID，避免客户端
    `sc_item_pft_uprank` 误删主道具；全量背包刷新负责同步剩余数量。
- **测试**：
  - `vertical_slice.py`（新增 2 条）：2/8/7/3/6 拒绝且不消耗（10769 rank10，
    10719×15 保留）；5 个 stage 把 10769 从 rank 10 推到 15（材料 1..5 份 10719、
    5000 个 20044、465,000,000 金币），响应逐级 rank 11..15、材料列表与
    `item_rank`/装备保留一致，满级后再请求回 5。
  - `persistence_check.py` phase 95（3 条）：SQL 预置 rank 10/10/1/15 行，验证
    2/8/7/3/4/5/6 拒绝且不移行；补 20044 后 10770+10720 成功升到 rank 11（扣 5m
    金币、500 进阶石、1 材料）；SIGKILL 后 rank 11/空金币/行保留且下一空阶段回 6，
    schema 当时为 v65（当前 v67）。

## 15. 切片 10：传奇锻造进阶（`cs_legend_uprank 0x29B0` → `0x29B1`）

- **反编译依据**：
  - `ItemManager::cs_legend_uprank @0x1c95148` 写 `u16 0x29B0 + u64 itemUID +
    u64 itemGerID`；`sc_legend_uprank @0x1ca3df4` 先读 `u8 status`，`1` 成功时读
    `u64 itemUID + u8 newLegendLevel`，把 `ItemData+0x62` 设为 newLegendLevel。
  - 客户端 `PM_NodeEquipmentTrainPerfectEnhanceMain::onServerMsgRecv` 对 `0x29B1`
    的 0..6 状态跳表文案（0x23d1990 跳表）：0 功能未开放、1 成功、2 对应装备不存在、
    3 对应装备不能进行传奇锻造、4 对应装备传奇锻造已达到最大、5 对应装备完美精炼
    等级不满足要求、6 传奇锻造材料不足；成功后播 `chuanqi_ger` 并按新
    `legendLevel` 重绘技能槽。
  - `PM_PerfectEnhanceManager::initPerfectEnhanceXml @0x1b7a818` 读取
    `xml/item/rank_item_perfect` 的 `<stage legendary="101..105" needrank="11..15">`：
    `PM_EquipRankPerfectEnhanceAddData::setlegendaryRank` 值 101..105 作为阶段键，
    `needrank` 由属性读入但客户端未直接使用（服务端用于校验完美精炼 rank）。
    消耗字段 `phyitem1..5` 或 `magitem1..5` 是五槽数量（200,200,200,200,1000）。
  - 材料物品 id 映射来自 `PM_NodeEquipMentTrainButton::isEquipCanPerfectLegend
    @0x15bc5e4` 与 `PM_NodeEquipmentTrainPerfectEnhanceMain::onResetWnd2` 的
    `costtype` 分支：1 → 32027,32028,32029,32030,32035；2 → 32031,32032,32033,
    32034,32035；5 → 32096,32097,32098,32099,32035。传奇成品在
    `xml/description/legendary_item` 的逆向行 `costtype=-1, legitem=前体`，前体行
    带正向 `costtype`。
- **服务端实现**：
  - `Catalog` 新增 `PerfectLegendStepProto{legendary_rank, need_rank, phy[5],
    mag[5]}`，解析 `rank_item_perfect` 的传奇 stage 并提供
    `FindPerfectLegendStep` / `PerfectLegendStepCount`。
  - schema v66 新增 `item_legend(role_id,item_id,legend_level)` PK
    `(role_id,item_id)`（幂等 `CREATE TABLE IF NOT EXISTS`，v65→v66）；`Role`
    新增 `item_legends` / `ItemLegendLevel` / `SetItemLegendLevel`，
    `ConsumeItem`、膜拜装备消耗与传奇锻造重键同步维护，`SaveItemLegends` /
    `LoadItemLegends` 在 `SaveRole` 事务中整表 DELETE+INSERT 并清理非法/无物品行；
    `WriteItemRecord` 与 `WriteEquipRecord` 输出 `ItemData+0x62` 真实 legendLevel。
  - `OnItemLegendUpRank` 校验顺序：主道具不存在 → 2；无传奇阶段（例如前体）→ 3；
    legendLevel >= 5 → 4；按 `101+legendLevel` 找阶段；主装备的逆向传奇行解析出
    前体正向 costtype；`currentRank < need_rank` → 5；材料不足 → 6；成功扣 5 槽材料
    （costtype 1/2/5 对应映射）、`SetItemLegendLevel(level+1)`、`SaveRole`（失败
    全量回滚）并回 `{u8 1, u64 itemUID, u8 newLegendLevel}` + `PushBagRefresh`。
- **测试**：
  - `vertical_slice.py`（新增 2 条）：2/3/5/6 拒绝且不消耗；补 costtype1 材料后
    10769 连续 5 次 legend 0→5（每级消耗 200/200/200/200/1000，共 1000/1000/
    1000/1000/5000），装备记录 legend_level=5，满级再请求回 4。
  - `persistence_check.py` phase 96（3 条）：v65 库迁移到 v66、`item_legend` 列校验；
    2/3/5/4/6 拒绝不扣料；costtype 1/2/5 三种主装备各升 1 级并验证对应材料组扣空；
    SIGKILL 后等级/rank/装备 legend 字段/扣料与表行保留，下一阶段 needs rank 12
    回 5。

## 16. 切片 11：神赐锻造（`cs_item_god_forge 0x29B8` → `0x29B9`）

- **反编译依据**：
  - `ItemManager::cs_item_god_forge @0x1c95408` 写 `u16 0x29B8 + u64 itemUID +
    u64 itemGerID`；`ItemManager::sc_item_god_forge @0x1cab30c` 先读 `u8 status`，
    `1` 成功时读 `u64 itemUID + u16 newItemID` 并按 uid 找 ItemData 设
    `ItemData+0x28` 后刷新；状态 2..5 对应 `0x23ee980..0x23ee9d8` 文案：
    2 失败,不是神装、3 失败,精炼等级不足、4 失败,传奇锻造等级不足、5 失败,材料不足。
  - 调用方 `PM_LayerGodForge::onGodForgeClick @0x16b1430` 传物品 UID 与
    `getItemGerID()`；`PM_LayerGodForge::onResetWnd` 按物品 id 依次查
    `getGodForgeItemTemplate`（`xml/item/transformpink`）、
    `getUniqueForgeItemTemplate`（`xml/blackgold_forge`）、
    `getPinkTrainerPinkTemlate`（`xml/pink_trainer_pink`），分别显示目标 id
    与所需材料数量；`TK_NodeItemUnit::initNormal` 的入口门槛为 transformpink
    需 `rank > 9`（传奇形态另需 rank 15 + legendLevel 5：`rank > 14 &&
    legend > 4`），blackgold 需 `isPinkEquip && rank > 99`，trainer pink 需
    `rank > 9`。`xml/item/item` 的 `RankMax` 对应 15/10/100。
  - 三张配表：`xml/item/transformpink` 48 行（`itemid/pinkitemid` + 1 条
    `reward itemtype=1 itemid/itemnum`，如 10769->10801 + 32100×1）；
    `xml/blackgold_forge` TSV 104 行（`oldid newid item1 itemnumb1`，如
    10837->13001 + 32159×5）；`xml/pink_trainer_pink` TSV 12 行
    （`ID NewID StuffID Num`，如 15813->16813 + 32150×2）。
- **服务端实现**：
  - `Catalog` 解析三张表合并为 `ForgeRecipeProto{old_item_id,new_item_id,
    material_id,material_count,kind}`（kind 1 transformpink / 2 blackgold /
    3 trainer pink），提供 `FindForgeRecipe`；`ItemProto` 新增 `rank_max`
    （解析 `RankMax`）。
  - `OnItemGodForge` 校验顺序：非法/缺失/不在三表内 → 2；rank 低于门槛
    （transformpink = 源 `RankMax`，blackgold = 100，trainer = 10）→ 3；
    transformpink 传奇形态（`legendary_item` 逆向行 `costtype < 0`）且
    legendLevel < 5 → 4；材料堆叠不足 → 5；成功 `ConsumeItem` 后把背包堆叠
    item_id 从旧 id 改为新 id，并重键 `item_equips`/`item_levels`/
    `item_enchants`/`item_up_stars`/`item_ranks`/`item_legends`（新 id 已存在则
    合并 stack 并按既有重键规则移行），`SaveRole` 失败全量回滚；应答
    `{u8 1, u64 oldUID, u16 newItemID}` 并 `PushBagRefresh`（内部含装备列表）。
  - `item_rank` 持久化上限由 15 放宽到 `kMaxStoredItemRank=100`（无 DDL/schema
    变化，`item_rank` 列本就是 INTEGER），以保留超凡/粉装 0..100 rank。
- **测试**：
  - `vertical_slice.py`（新增 2 条）：缺失/非三表物品回 2，10770 低精炼 3、
    10837/15813 低精炼 3、10769 缺 32100 回 5 且不消耗；补 32100 后
    10769->10801 成功、32100 扣空、10769 从背包消失、10801 增加并继承装备槽。
  - `persistence_check.py` phase 97（3 条）：SQL 预置 rank 15/15/100/10 与
    10769 legend 5，验证 2/2/4/5/5/5 拒绝不消耗；补三种材料后三表各锻造一次
    （10801/13001/16813）并核对背包、rank、legend、装备行与 DB 行；SIGKILL
    后全部保留且旧 uid 再请求回 2（本切片无 schema 改动；当时 v66，当前 v67）。

## 17. 切片 12：符文精炼升品（`cs_item_stone_uprank 0x29A8` → `0x29A9`）

- **反编译依据**：
  - `ItemManager::cs_item_stone_uprank @0x1c95c20` 写 `u8 0 + u16 0x29A8 +
    u64 主符文UID + u64 主符文gerID + u64 材料符文UID`；调用方
    `PM_NodeEquipmentTrainStoneEnhance::onCommit @0x19f0d64` 传
    `(itemUID = this[0x1c8], itemGerID = mainItem.getItemGerID(), costItemUID =
    this[0x1d0])`。
  - `ItemManager::sc_item_stone_uprank @0x1caeda4` 先读 `u8 status`，`1` 成功时
    读 38 字节 `ItemData::ReadFromItemSteam` 记录，再读 `u64 mainUID +
    u64 costUID`（按 mainUID 找 ItemData，把记录里的 `+0x2a` level、`+0x2c`
    rank、`+0x5c` exp 写回，再 `removeItemByUID(costUID)`）；状态 2..8 对应
    `0x23eee10..0x23eef18` 文案：2 没有找到主符文、3 被精炼的不是符文、
    4 主符文已达到最大品阶、5 没有找到材料符文、6 材料符文与主符文不是同种符文、
    7 需要的金币不足、8 精炼的等级没有对应的消耗配置。
  - 客户端 `PM_NodeEquipmentTrainStoneEnhance::getCostItem @0x19f5a80`：
    新 rank = `min(RankMax, 主rank + 材料rank + 1)`；金币 = `stone_level_consume`
    中 `(star, 新rank)` 累计值减去主rank与材料rank的累计值，类别按
    `ItemManager::isSecondKindStone`/essence 区分 `<stone>`（1）与
    `<stoneessence>`（2）；材料要求同 `ItemData.getItemType()` 且模板 Star 相同
    （同 Type+Star 的不同变体 id 可互喂）。成功后经验相加，用
    `TK_StoneData::getLevelByStarAndExp / getSpecialLevelByStarAndExp` 按
    `stone_exp` / `stone_essence_exp` 查表（逐行覆盖，按 star、isPink、
    secondKind/type 匹配，`exp <= 当前经验`）得到新 level。
  - `TK_StoneData` 配表：`xml/item/stone_level_consume`（`<stone>` star2..7 与
    `<stoneessence>` star5..7，各 10 个 ranks，coin 为 1..10 累计值）、
    `xml/item/stone_exp` 与 `stone_essence_exp`（`<level value star exp
    [type] [ispink] [isgod]>`）。符文类型为 41..44、57..60、81..88；精华类型
    57..60、85..88。
- **服务端实现**：
  - `Catalog` 新增 `StoneEnhanceCostProto` / `StoneExpProto` 与相关解析：
    `IsRuneItemType`、`IsEssenceStoneType`、`IsSecondKindStoneType`、
    `FindStoneEnhanceCost(star, ranks, essence)` 及按 XML 顺序扫描的
    `StoneLevelForExp(item_id, type, star, exp)`。
  - schema v67 新增 `item_exp(role_id,item_id,item_exp)` PK
    `(role_id,item_id)`（幂等 `CREATE TABLE IF NOT EXISTS`，v66→v67）；
    `Role` 新增 `item_exps` / `ItemExp` / `SetItemExp`，`ConsumeItem` 与神赐锻造重键同步维护；`SaveItemExps` / `LoadItemExps` 随 `SaveRole` 事务
    DELETE+INSERT 并清理非法/无物品行；`WriteItemRecord` 与
    `WriteEquipRecord` 的 `ItemData+0x5c` 输出真实 exp。
  - `OnItemStoneUpRank` 校验顺序：主符文不存在 → 2；非符文类型 → 3；
    主 rank >= `RankMax`（默认 10）→ 4；材料不存在 → 5；
    `cost_id == main_id` 或 Type/Star 不同 → 6；新 rank 无消耗配置 → 8；
    金币不足（含累计值相减为负时的无符号 wrap）→ 7。成功后按公式更新主符文
    rank、exp 与 level（level 由 `StoneLevelForExp` 重算），扣金币、扣掉 1 个材料
    （`ConsumeItem` 同步清状态），`SaveRole` 失败全量回滚；应答
    `{u8 1, 38字节 ItemData, u64 mainUID, u64 costUID}` 并 `PushCurrency` +
    `PushBagRefresh`。
- **测试**：
  - `vertical_slice.py`（新增 3 条）：未知主符文 2、非符文 3、缺材料 5、
    异 Type/异 Star 材料 6 且不消耗；卖 33107 备足金币后 5018(rank0)+5019(rank0)
    → rank1 扣 16,000,000；再用 rank1 的 5018 喂 5017(rank0) → rank2，扣
    `41,600,000 - 16,000,000 = 25,600,000`，验证材料 rank 计入公式。
  - `persistence_check.py` phase 98（4 条）：删除 `item_exp` 并回拨 v66，
    启动迁移到 v67 且建表；SQL 预置 5018 rank1/exp50、5019 rank2/exp100、
    5017 rank10 与金币 1000，验证 2/3/4/5/6/6/7 拒绝且行不变；补金币后
    5018+5019 → rank4、exp150、level2，扣 73,600,000，DB 行与消耗清理正确；
    SIGKILL 后 rank/exp/level/金币保留、旧 5019 回 5、rank10 5017 回 4。

## 18. 切片 13：符文传奇锻造（`cs_item_stone_legend 0x29B2` → `0x29B3`）

- **反编译依据**：
  - `ItemManager::cs_item_stone_legend @0x1c95240` 写 `u8 0 + u16 0x29B2 +
    u64 选中物品UID + u64 itemGerID`；调用方
    `PM_NodeEquipmentTrainLayerLegendMain::onStartLegendClick @0x19c1844`。
  - `ItemManager::sc_item_stone_legend @0x1cae228` 先读 `u8 status`，`1` 成功时
    再读 `u64 newUID + u64 oldUID + u8 pos + u64 gerID`（按服务端应答回填
    `TK_Message::showMessage`、`getItemDataByUID`、`removeItemByUID`、
    `setItemGerID`/`setItemPos`、阵型 `equipDownByItemUID`/`equipUpByItemUID`
    与 `setItemWorlRankTeamGerID`）。
  - 客户端 `PM_NodeEquipmentTrainLayerLegendMain::selectLegendCost @0x19d59f8`：
    `+0x2e8` 为 1/2/5 走 `xml/description/legendary_item` 白名单 transformpink
    （如 10719→10769）；`usw` 为 3 为普通符文路径、4 为精华符文路径，候选需
    模板 `Star == 7` 且 `ItemData+0x2c rank > 9`；`ItemManager::isSecondKindStone
    @0x1ca2db4` 对 Type 81..88 返回 1；`ItemData` 类型字节 `+0x1a` 区分
    0x4b/0x4c 等神装类型。
  - `xml/legendary` 注释 `type = 1 阿波罗，2 创世，3 普通符文，4 精华符文，
    5 肉装传奇锻造`：typeID 3 消耗 `32066`×200（符文晶石）、typeID 4 消耗
    `32067`×200（精华符文晶石），其余 1/2/5 各 4×200 材料。
    `xml/item/item`：32066 `符文晶石` Type 19、32067 `精华符文晶石` Type 19；
    6 星符文 5017..5028（Type 41..44），7 星符文 5035..5046；7 星精华
    5055..5058（Type 57..60）与 5047..5054；神符文 5063..5066（Type 73..76）、
    神精华 5059..5062（Type 77..80），均 `Star=7`、`RankMax=10`。
    `xml/description/legendary_item` 只有 costtype 1/2/5 的目标映射，3/4
    目标由客户端类型映射与配表 item 完整列表推导：41..44 → 73..76（5063..5066），
    57..60 → 77..80（5059..5062, 7 星）。
- **服务端实现**：
  - `Catalog::IsRuneItemType` 纳入神符文 73..80；新增 `IsGodStoneType`
    与 `FindLegendaryStoneTarget(item_id)`（41..44 → type+32 的 Star=7 行，
    57..60 → type+20 的 Star=7 行）。
  - `OnItemStoneLegend` 校验顺序：选中物品不存在 → 2；已为神符文/神精华
    （Type 73..80）→ 5；非符文/精华（Type 不在 41..44、57..60）→ 4；模板
    Star != 7 或 rank < 10 → 4；目标或 `xml/legendary` 消耗组缺失/为空 → 3；
    材料不足（含金币/钻石/徽章类 ID 处理）→ 6；成功扣 `32066`/`32067`×200，
    将旧背包堆叠 item_id 改为目标 id（目标已存在则合并 count 并清理旧状态行），
    同时重键 `item_equips`/`item_levels`/`item_enchants`/`item_up_stars`/
    `item_ranks`/`item_legends`/`item_exps`，保留原 `gerID`/`pos`；
    `SaveRole` 失败全量快照回滚。应答 `{u8 1, u64 newUID, u64 oldUID, u8 pos,
    u64 gerID}`，新目标不在背包时预推 `0x2975` 38 字节 ItemData，并
    `PushBagRefresh`。无 schema 改动，状态持久化复用现有各表。
- **测试**：
  - `vertical_slice.py`（新增 3 条）：备 5037/5057 各 5 份与 5038/5064/10101，
    各用 4 次 `item_up_rank` 同 id 升到 rank 10 并把 5037 装备到槽位 1；
    未知 999999→2、非符文 10101→4、低 5038→4、已有神符文 5064→5、无材料
    5037→6 且不消耗；补 32066/32067×200 后 5037→5063（扣 32066，pos1/ger
    迁移）、5057→5061（扣 32067，pos0/ger0），5063 再请求→5。
  - `persistence_check.py` phase 99（3 条）：SQL 预置 5037/5057 rank10、
    level5/6、exp1920/3840 与 5037 装备行；拒绝 2/4/4/5/6 不消耗不丢行；
    补材料后 5037→5063、5057→5061，核对背包、rank/level/exp/equip DB 行；
    SIGKILL 后全部保留，两个神符文再请求均回 5，schema 仍 v67。

## 19. 切片 14：粉色装备升品（`cs_item_up_rank_pink 0x29B6` → `0x29B7`）

- **反编译依据**：
  - `PM_NodePinkEquipmentTrainEnhance::confirm @0x19c9688` 读取成员
    `+0x1c8` 的 itemUID、ItemData `+0x38` gerID、`+0x66e` 材料 itemID 与
    `+0x670` 数量；`ItemManager::cs_item_up_rank_pink @0x19c955c` 写
    `u8 0 + u16 0x29B6 + u64 itemUID + u64 itemGerID + u16 materialID +
    u32 materialCount`。
  - `ItemManager::sc_item_up_rank_pink @0x19d1088` 先读 `u8 status`，`1` 成功时
    读 `u64 itemUID + u8 newRank + u32 rankOverTim`，调用 ItemData
    `setItemRank`（`+0x2c`）与 `setItemRankOverTim`（`+0x4c`），随后刷新/回退
    面板；非 1 状态显示文案 key `23001443 + status`（本服状态 2 主道具缺失/非
    粉装、3 满品阶、4 材料不足、5 材料不匹配、6 配置缺失）。
  - `PM_NodePinkEquipmentTrainEnhance::init @0x19cfca8` 在模板
    `SubStar==2` 时置 `this[0x66c]=1`；`initConfig @0x19cf6d8` 按模板
    Type/SubStar 选择 6 张 `xml/item/*_rank_level` 累计阈值表：
    61/62/108..111 → `super_speed_equip_rank_level`；73..76 →
    `super_stone_equip_rank_level`；77..80 → `super_stone_essence_rank_level`；
    47..55/112..114 → `super_trainer_equip_rank_level`；SubStar==2 →
    `blackgold_equip_rank_level`（0..30，满级 6100）；其余 →
    `super_equip_rank_level`（0..100，满级 20010000）。`bg_speed_equip` 的
    `rankrate` 列按 itemID 缩放 needexp（当前 36 行全为 100，即不变）。
    `onResetWnd @0x19d13e4` 用 `(rankOverTim - threshold[rank]) /
    (threshold[rank+1] - threshold[rank])` 画进度，并对 SubStar==2 用
    `MAX_UNIQUE_RANK=30`；rank==100 进入满级分支。因此服务端把 SubStar==2
    无存储行的 rank 默认值从 100 修正为 0。
  - `ItemManager::initPinkEquip @0x1ca498c` 加载材料经验表：
    `super_equip_rank_cost`（20101=100,20102=500,20103=3000,20104=10000,
    21217=20010000）、`super_stone_rank_cost`（21176..21179）、
    `super_trainer_equip_rank_cost`（21200..21203）与
    `blackgold_equip_rank_cost`（按目标装备 id 再按材料 id，如 13001..13006
    用 32159=100）。
- **服务端实现**：
  - `Catalog` 解析 6 张等级表（`PinkRankLevelProto`，按 level 排序）、4 张材料
    经验表及 `bg_speed_equip.rankrate`；新增 `PinkRankKindFor`、
    `FindPinkRankLevels`、`PinkRankNeedExp`、`PinkMaterialExp`；
    `WriteItemRecord` 新增 rank_over_tim 参数，`WriteItemRecord` /
    `WriteEquipRecord` 的 `ItemData+0x4c` 输出真实 rankOverTim。
  - schema v68 新增 `item_rank_over_tim(role_id,item_id,rank_over_tim)` PK
    `(role_id,item_id)`（v67→v68 幂等 `CREATE TABLE IF NOT EXISTS`）；
    `Role` 新增 `item_rank_over_tims` / `ItemRankOverTim` /
    `SetItemRankOverTim`，`ConsumeItem`、膜拜装备消耗、神赐锻造/传奇锻造/
    符文传奇锻造重键与快照回滚同步维护；`SaveItemRankOverTims` /
    `LoadItemRankOverTims` 随 `SaveRole` 事务 DELETE+INSERT 并清理非法/无物品行。
  - `OnItemUpRankPink` 校验顺序：主道具缺失/非粉装 → 2；无等级表 → 6；
    rank >= 表最高级 → 3；材料经验为 0（类型不匹配）→ 5；材料缺失/数量不足/
    数量 0 → 4。成功后扣除材料，`total = 原 rankOverTim + count * exp`，按满级
    阈值封顶，逐行比较累计阈值得到新 rank（支持跨级与未升级仅积累经验），写入
    `item_rank` 与 `item_rank_over_tim`；`SaveRole` 失败全量快照回滚。应答
    `{u8 1, u64 itemUID, u8 newRank, u32 rankOverTim}` 并 `PushBagRefresh`。
- **测试**：
  - `vertical_slice.py`（新增 3 条）：10838（super_equip）与 13002（blackgold）
    备料，未知/非粉装回 2、错表材料 21176 回 5、缺 31 份与 0 份回 4；20101×1
    只加 exp100 不变 rank；20102×30→rank1/exp15100、20104×2→rank2/exp35100；
    13002+32159×2→rank2/exp200；21217×1 封顶 rank100/exp20010000，满级再请求
    （即使错材料）回 3 且不扣材料。
  - `persistence_check.py` phase 100（5 条）：删除 `item_rank_over_tim` 回拨
    v67，迁移到 v68 并建表；SQL 预置 10837 rank1/exp15000 与装备行，拒绝
    2/2/5/4/4 且行不变；20104×2 → rank2/exp35000 并核对背包、装备记录与 DB；
    13002→rank2/exp200、10837 封顶 rank100/exp20010000、满级再请求回 3；
    SIGKILL 后 rank/rankOverTim/装备记录/剩余材料与 v68 全部保留。

## 20. 切片 15：符石吞噬（`cs_stone_eat 0x2992` → `0x2993`）

- **反编译依据**：
  - `PM_NodeEquipmentTrainStoneUpdate::onLevelUp @0x19f0948` 在目标等级未满 10
    时收集 8 个材料槽并把 UID 数组传给 `ItemManager::cs_stone_eat
    @0x1c941d0`；`cs_stone_eat` 写 `u8 0 + u16 0x2992 + u64 itemUID +
    u64 targetGerID + u16 count + count x u64 materialUID`。
  - `ItemManager::sc_stone_eat @0x1caf01c` 成功时读 `u8 1 + u64 itemUID +
    38 字节 ItemData + u64 newExp + u8 newLevel`（后两个字段读入局部变量后未使用），
    替换目标 ItemData 并按客户端列表逐个移除材料；随后
    `PM_NodeEquipmentTrainStoneUpdate::onServerMsgRecv` 重置节点并刷新。非 1 状态
    文案位于 `0x23eef50..0x23ef028`：2 被吞噬符文中有已上阵符文、3 被吞噬符文数量
    不正确、4 被吞噬符文在背包里找不到、5 该符文不存在、6 该符文经验已满、
    7 未知原因、8 经验卡牌不能吞噬其他卡牌。
  - `caculateAddExp @0x19af1bec` 对每个材料累加 `material.exp +
    baseExp(star, type) * (rank + 1)`：普通材料按 `getStoneOriginalExpByStar`
    （Type40 经验卡牌 2..7 星为 18/72/300/600/1200/1800；Type81..84 的 5..7 星为
    900/1800/3000；其余 2..7 星为 9/36/150/300/600/1000）；Type57..60 与
    Type85..88 走 `getStoneSpecialOriginalExpByStar`（5..7 星分别为
    600/1200/2000 与 1800/3600/6000）。目标等级表按目标 Type 选择
    `stone_exp`（符文 41..44、73..76、81..84 及经验卡牌 40）或
    `stone_essence_exp`（精华 57..60、77..80、85..88），匹配 star、isPink
    （`super_equip` 集合）与 isSecondKind（Type81..88），最高 10 级。
- **服务端实现**：
  - `Catalog` 新增 `StoneMaterialBaseExp` 与 `StoneMaxExp`，复用现有
    `StoneLevelForExp` / `stone_exp` / `stone_essence_exp` 表；无需解析新表。
  - `OnStoneEat` 校验顺序：目标缺失或非符文类型 → 5；目标 Type40 经验卡牌 →
    8；材料数量 0 或 >8 → 3；材料 UID 解析失败、重复、等于目标或非符文/非
    Type40 → 3；材料不在背包 → 4；材料已上阵（`role.equips`）→ 2；目标
    exp 达到该星级上限或等级已 10 → 6。成功后按公式累加总经验并封顶到该星级
    10 级阈值，按表重算 level，扣除材料，写入 `item_level`/`item_exp`；
    `SaveRole` 失败全量快照回滚并回 7。成功应答 `{u8 1, u64 itemUID,
    38 字节 ItemData, u64 newExp, u8 newLevel}` 并 `PushBagRefresh`。
  - 无 schema 改动（复用 v62 `item_level` 与 v67 `item_exp`）；材料耗尽由
    `ConsumeItem` 同步清理所有 item 状态表。
- **测试**：
  - `vertical_slice.py`（新增 5 条）：拒绝 5/8/5/3/4/3/2 且不消耗；5002+5030
    进 5001 得 exp81/level4；rank1 的 5004 按 9*(1+1)=18 累加到 exp99/level4；
    5031/5032 推至 exp399 level7 → exp990 level10 封顶，再吃 5033 回 6 不消耗；
    Type60 精华目标 5048 吃 Type59 材料 5049 走 essence 表得 exp600/level3。
  - `persistence_check.py` phase 101（5 条）：装备材料 5003 后拒绝
    5/8/3/4/3/2 且 DB `item_level`/`item_exp` 无行；5002→exp9/level2 落库；
    SQL 预置 5004 rank1 后 5004→exp27/level3 落库；5031/5032/5033 封顶
    level10/exp990，满级再吃回 6，5048+5049→exp600/level3；SIGKILL 后
    5001/5048 的 `item_level`/`item_exp`、剩余 5016、装备行 5003 与 v68 全保留。

## 21. 切片 16：宝物精炼（`cs_item_eat 0x2989` → `0x298A`）

- **反编译依据**：
  - `TK_LayerTreasureEnhance::cs_item_eat_rank @0x1d4b2e4` 把目标 UID 与
    选中的材料数组交给 `ItemManager::cs_item_eat @0x1c95890`；后者写
    `u8 0 + u16 0x2989 + u64 itemUID + u64 targetGerID + u16 count +
    count x u64 materialUID`。
  - `ItemManager::sc_item_eat @0x1caeb78` 成功时读 `u8 1 + u64 itemUID +
    u8 newRank + u16 newExp`，直接写 `ItemData+0x2c`/`+0x5c`，随后按请求时
    记录的材料 UID 逐个 `removeItemByUID`；失败文案位于
    `0x23eedb0` 精炼失败、`0x23eedc0` 被精炼宝物中有已装备宝物（状态 2/3）、
    `0x23eede8` 该宝物已满阶（状态 4）、`0x23eee00` 数据不存在（状态 5）。
  - UI 侧：`onUpdateClick` 拒绝目标 rank≥9、空材料或已选数量 >3；材料选择
    列表 `TK_LayerListTreasureEnhance::init` 只列 `getUsed()==false`、模板
    `Star<5` 且非目标的物品；`onAutoComplete` 只挑 rank0、未装备、Star<5
    且最多 4 个槽位的物品；`onResetWnd` 计算每份材料贡献
    `material.exp + 10`（`ItemData+0x5c + 10`）。
  - `ItemManager::initExp @0x1d98998` 解析 `xml/item/treasure_exp` 的
    `exp`/`exp5` 两列（rank 0..8 累计阈值，缺省阈值 20/70/…/3520 与
    40/140/…/7040）；`getRankByExp` 按累计阈值返回 0..9，目标模板 Star 恰为
    5 时走 `exp5` 列，其余走普通列；`getExpByRank(rank)` 返回下一阶阈值。
- **服务端实现**：
  - `Catalog` 解析 `/xml/item/treasure_exp` 到 `treasure_exp_` /
    `treasure_exp5_`，提供 `TreasureExpForRank`、`TreasureRankForExp`、
    `TreasureMaxExp`；`IsTreasureRankItem` 要求 `RankMax>0` 且非符文类
    （解码后的 v9.7.1 `xml/item/item` 没有旧版 Types 4..17 / 25..32，
    因此接受其它可升品非符文物品，保持客户端材料 Star<5 / rank0 规则）。
  - `OnItemEat` 校验顺序：目标缺失或非升品物品 → 5；目标 rank≥9 → 4；
    材料数 0 或 >4 → 3；材料 UID 解析失败、重复、等于目标、非升品、Star≥5
    或 rank≠0 → 3；材料缺失 → 5；材料已装备（`role.equips`）→ 2。成功后
    累加 `target.exp + Σ(material.exp + 10)`，按目标 Star 阈值表封顶到 rank 9
    阈值并重算 rank；按客户端行为整堆消耗每个材料 UID（`ConsumeItem` 使用
    材料完整 count），写 `item_rank`/`item_exp`；`SaveRole` 失败全量快照回滚回
    5。成功应答 `{u8 1, u64 itemUID, u8 newRank, u16 newExp}`，客户端
    `sc_item_eat` 自行删材料并回写 ItemData，无需额外 bag push。
  - 无 schema 改动（复用 v65 `item_rank` 与 v67 `item_exp`）；
    `ItemData+0x2c/+0x5c` 通过既有 `WriteItemRecord`/`WriteEquipRecord` 输出。
- **测试**：
  - `vertical_slice.py`（新增 5 条）：拒绝 5/5/3/3/3/2/3/3/3 且不消耗；
    10102 吃 10202+10205 得 exp20/rank1；Star5 目标 10502 吃两份材料得
    exp20 仍 rank0（exp5 阈值 40）；再吃一份到 exp30/rank0；第四份到
    exp40/rank1。
  - `persistence_check.py` phase 102（5 条）：SQL 预置 10302 rank1、10303
    rank9、10312 exp50 后拒绝 5/5/3/3/3/2/3/4/3/3/3 且 DB 行不变；
    10102 吃 10308+10309→exp20/rank1 落 `item_rank`/`item_exp`；10502 吃
    10306+10310→exp20/rank0 只写 `item_exp`；10502 吃 10312 带入 50+10=60
    →exp80/rank1 并清掉 10312 的 `item_exp` 行；SIGKILL 后 rank/exp 行、
    装备行 10305、满阶 10303（仍回 4）与 v68 保留。

## 22. 切片 17：装备退化（`cs_item_down_rank 0x29A4` → `0x29A5`）

- **反编译依据**：
  - `PM_LayerItemRestore::cs_item_down_rank @0x1739618`（`PM_NodeEquipmentTrainRestore::cs_item_down_rank @0x1ac5ca8`
    相同）写 `u8 0 + u16 0x29A4 + u64 itemUID + u64 itemGerID`，其中
    `itemGerID` 取 `ItemData::getItemGerID`；请求对象期望回包 `0x29A5`。
  - `PM_LayerItemRestore::sc_item_down_rank @0x163934c` 先读 `u8 status`：
    `1` 成功时按顺序读 `u16 count`、`count ×
    PM_RewardView::readRewardTemplateValue`、`u64 itemUID`、`u8 newRank`，
    随后对 `itemUID` 调用 `setItemRank(newRank)` 并播放还原动画；状态 2..5
    对应的客户端文案地址为 `0x23a9038` 装备品阶为0、`0x23a9050` 没有这个装备、
    `0x23762e0` 消耗品不足、`0x23a9068` 道具类型不符合。
  - UI 侧 `PM_NodeEquipmentTrainRestore::onResetWnd` /
    `PM_LayerItemRestore::onResetWnd` 展示 `rank` 与 `rank-1` 的属性对比，
    并创建 `PM_NodeRewardItem::create(star + 10, 0)`：返还的是星级对应的装备箱
    （`11..17` = 1..7 星装备箱）；`onCommitClicked` 仅在物品已有附魔或 rank>10
    且传奇配置 `costtype>0` 时弹二次确认，不要求额外材料或金币。
- **服务端实现**：
  - 新增 `OnItemDownRank`：读 `{u64 itemUID, u64 itemGerID}`；校验顺序：
    物品缺失/非 `uint32` UID → 3（没有这个装备）；模板缺失、`IsRuneItemType`
    或 `rank_max == 0` → 5（道具类型不符合）；`ItemRank == 0` → 2（装备品阶
    为 0）；模板星级无对应 `10+star` 装备箱 → 5；否则把 `item_rank` 减 1
    （到 0 时删除行），`AddItem(10 + star, 1)` 并 `SaveRole` 成功才提交，
    失败用 `items` / `item_ranks` / dirty 快照回滚并回 4（消耗品不足/入库失败）。
  - 成功应答 `{u8 1, u16 1, {u8 6, u32 (boxID<<16|1)}, u64 itemUID,
    u8 newRank}` 并 `PushBagRefresh`，让客户端同步返还的装备箱数量；无 schema
    改动，复用 v65 `item_rank` 与既有 `WriteItemRecord`/`WriteEquipRecord`
    输出 `ItemData+0x2c`。
- **测试**：
  - `vertical_slice.py`（新增 3 条）：新账号物品 10201 吃掉 10207×2 升到
    rank2 后，缺装备 3、非装备 5034 回 5、rank0 的 10103 回 2 且背包/rank 不变；
    10201 rank2→1 返还 2 星箱 12；rank1→0 删除 rank 状态并叠到箱 12×2，
    再次请求回 2。
  - `persistence_check.py` phase 103（4 条）：SQL 预置 10201 rank2、5005 rank5
    后拒绝缺装备 3、非装备 5034 与符文 5005 回 5、rank0 10207 回 2 且 DB 行
    不变；10201 rank2→1 落库 `item_rank=1` 且返还箱 12；rank1→0 删除 10201
    行并叠到箱 12×2，第三次回 2；SIGKILL 后箱 12×2、5005 rank5、10201 无行
    与 v68 保留，符文仍回 5、10201 仍回 2。

## 23. 切片 18：一键换装（`cs_item_auto_up_equip 0x2990` → `0x2991`）

- **反编译依据**：
  - `ItemManager::cs_item_auto_up_equip @0x1d96630` 写
    `u8 0 + u16 0x2990 + u64 gerUID + u8 mode`，期望回包 `0x2991`；客户端
    `ItemManager::sc_item_auto_up_equip @0x1c96718` 是 8 字节空实现，两个调用页
    `PM_LayerFormationGerEquip::onServerMsgRecv @0x152445b0` 与
    `PM_LayerFormationTrainerEquip::onServerMsgRecv @0x154d460` 在 `cmd==0x2991`
    时只读一个 `u8 status`：0 刷新 `refreshEquipInfo/refreshGemInfo/refreshAttrInfo`，
    非 0 弹错误文本。
  - 调用点：`PM_LayerFormationGerEquip::onChangeAllEquip @0x151ebac` 把 mode==6
    改写为 1 后发当前 gerUID + mode；`PM_LayerFormationTrainerEquip::onChangeAllEquip
    @0x15479b0` 在 mode==3 时本地拦死不发送，否则固定发 gerID=1000 + mode。
  - 槽位表：`DAT_0249b080`（精灵普通 12 槽 1,2,3,4,5,6,18,19,35..38）、
    `DAT_0249b040`（符文 11..13/15..17/23..28/34）、`DAT_0249b0b0`
    （Z 20..22）、`DAT_0249cbc0`（训练师 111..114、121..126）、
    `DAT_0249cba0`（训练师 131..133、140..142）；`xml/description/equiptype`
    给出各槽位解锁等级，`PM_LayerGeneralItemList::filterItemList` 与
    `ItemManager::updateSubArray` 给出 Type 分桶，`setRuneBigTypeByItemType`
    与训练师宝石/Z 纯晶的移除逻辑给出同组占位家族。
- **服务端实现**：
  - 新增 `OnItemAutoUpEquip`：读 `{u64 gerUID, u8 mode}`，应答单字节
    `u8 status`（0 成功、1 参数/保存失败、2 该页无可用候选、3 没有更高星/阶可换）。
    仅接受精灵 mode 1/2/4 与训练师 gerID=1000 的 mode 1/2；其余返回 1。
  - 槽位表：精灵普通 {1:Type1, 2:Type34, 3:Type2, 4:Type33, 5:Type36, 6:Type35,
    18:Type61, 19:Type62, 35..38:Type108..111}；符文 11..13 由
    Type41..44/73..76 按颜色占位（12 色族同组），15..17 同理
    Type57..60/77..80、23..25 Type81..84、26..28 Type85..88、34 Type89；
    Z 20..22 Type95 按 `SType` 颜色占位；训练师 111..114 Type115..118、
    121..126 Type50..55、131..133 Type47..49 按类型占位、140..142 Type112..114
    按类型占位。解锁等级按 `equiptype`（符文 60/80/100 等，训练师 100/60/80/...）。
  - 候选按 `(Star, SubStar, rank, level, itemUID)` 取最大，只考虑未装备物品与
    空槽/更高分槽位；同组占位家族互斥（替换本槽允许沿用同族）。成功后一次性
    修改 `role.equips`、置 `equips_dirty` 并 `SaveRole`，失败回滚旧 `equips`/dirty
    并回 1；成功 `PushBagRefresh` 同步 0x296D。`Catalog` 新增解析
    `xml/item/item` 的 `SType` 到 `ItemProto::sub_type`；无 schema 改动。
- **测试**：
  - `vertical_slice.py`（新增 3 条）：未知 ger/mode5 回 1，1 级未解锁符文/Z/
    训练师宝石页回 2；精灵普通 mode1 装 4 星护盾核心 10857 到槽 35 后再请求回 3；
    训练师 mode1 把最高星 Type50 装到槽 121 后再请求回 3。
  - `persistence_check.py` phase 104（3 条）：100 级新号验证未知 ger/mode5 回 1，
    精灵 1/2/4 与训练师 1/2 各成功一次并重复回 3；10857→槽35、5014/5013→槽11/12、
    17502/17501→槽20/21、15507→槽121、6010→槽131 落库且低星候选留在背包；
    SIGKILL 后槽位、DB `item_equip` 行、重复请求回 3 与 schema v68 保留。

## 24. 切片 19：装备兑换（`cs_item_x_get 0x29A2` → `0x29A3`）

- **反编译依据**：
  - `ItemManager::cs_item_x_get @0x1c95a54` 写 `u8 0 + u16 0x29a2 + payload`：
    请求为 `{u16 targetID, u16 count, count × u64 costUID}`；调用点是
    `PM_LayerExchangeEquipMain::OnExchangeClick` 与 `onCommit`，应答
    `sc_item_x_get @0x1cae9dc` 只读一个 `u8 status`，`status==1` 时遍历
    `ItemManager+0x290` 逐条本地删除消耗品，其余值走 `CCLog("sc_item_x_get
    errcode:%d")`。
  - 客户端常量文案：目标/消耗错误 5 档（兑换的物品不存在、消耗品不存在、
    消耗品类型不对、消耗品升过品阶、消耗品不足），面板标题 9 档（键石、Apollo/
    创世/Kryss 套装、训练师套、稀有物品等）。
  - `OnExchangeClick` 按 `this+0x374` tab 分发：mode 5 键石单件（`(costItemID<<32)|1`，
    校验 500 钻石）；mode 6/7/9 套装；mode 8 训练师（`getTicket()<100` 拦截）；
    目标 ID 常量来自 `onResetWnd`：键石 7010..7080、Apollo 10719..10724、
    创世 10725..10730、克瑞斯 10750..10755、训练师 15813..15818 / 6061..6063；
    `selectExchangeCost` 用 `ItemManager+0x1a8` 全物品减 `+0x1e8` 排除表，按星等、
    非粉装（`isPinkEquip` 读 `xml/item/super_equip`）、未使用、rank 0 与 Type
    （1/2/3/33..36；训练师 47..55）过滤；`xml/description/legendary_item` 正向
    `costtype>0` 与反向 `costtype=-1` 行给出前体/重键关系。
- **服务端实现**：
  - 新增 `OnItemXGet`：读 `{u16 targetID, u16 count, count×u64 costUID}`，应答单字节
    `u8 status`（1 成功、2 目标不存在、3 消耗品不存在、4 消耗品不足/货币或点券不足、
    5 类型不符、6 消耗品已升品 rank>0）。
  - mode 判定：`7010..7080` 步长 10 → 5；`10719..10724` → 6；`10725..10730` → 7；
    `15813..15818 / 6061..6063` → 8；`10750..10755` → 9；其它目标回 2。
    mode 5 只接受其它键石，扣 1 件目标键石 + 500 钻石并发放目标；mode 6/7/9 需 4 件
    与目标同星、rank 0、非粉装、未装备、非自身且 Type 1/2/3/33..36 的消耗品，排除
    `FindLegendaryTransform` 反向行后整栈消耗并发放目标；mode 8 需 4 件 Type 47..55
    （且校验点券 ≥100），整栈消耗并扣 100 点券；成功后改背包/货币并落库。
  - 改动前快照物品/装备/各 state 与 `_dirty`、`diamond`/`ticket`，保存或中途失败全量
    回滚并回 status 4；成功仅按 mode 推 `PushCurrency` / `PushTicket` 与
    `PushBagRefresh`。无 schema 改动。
- **测试**：
  - `vertical_slice.py`（新增 3 条，位于脚本末尾）：拒绝 2/3/4/5 且背包/钻石不变；
    mode 5 7010→7020 扣 500 钻石，mode 6/7/9 各四件 7 星换 10719/10725/10750；
    钻石不足时键石兑换回 4 且背包不动。
  - `persistence_check.py` phase 105（2 条）：拒绝 2/3/4/5/6；两次键石兑换扣 1000 钻，
    mode 6/7/9 各换 10719/10725/10750，mode 8 扣 100 点券换 15813 且第二次缺材料回 4；
    DB `item` 清空消耗品 / 新目标行、`item_rank` 10715=5 保留；SIGKILL 后背包、钻石 0、
    点券 50、rank5 拒绝与 schema v68 保留。

## 25. 切片 20：技能宝石合成（`cs_diamond_combine 0x5462` → `0x5463`）

- **反编译依据**：
  - `PM_NodeDiamondComposeUnit::onComposeClick @0x198dc58` 沿父链找
    `PM_LayerDiamondCompose`，调用 `ItemManager::cs_diamond_combine(materialTypeID, 1)`；
    节点字段 `+0x1c8` 是目标 `NextComposeID`、`+0x1ca` 是合成的材料 `TypeID`、
    `+0x1cc` 是数量。
  - `ItemManager::cs_diamond_combine @0x1c955f8` 写 `u8 0 + u16 0x5462 +
    u16 materialTypeID + u16 count`；`sc_diamond_combine @0x1c956e0` 只读
    `u8 status`，`PM_LayerDiamondCompose::onServerMsgRecv @0x14548c8` 按其弹提示：
    1 技能宝石合成成功、2 失败没有对应的目标技能宝石、3 失败合成需要的技能宝石
    不足、4 失败异常、5 失败消耗金币不足（字符串 `0x2392690/0x23926b0/0x23926e0/
    0x2392710/0x2392720`）。
  - `xml/item/skillstone`（254 行）给出 `id/NextID/PreID/coin/gerID/skilllock`，
    253 条有链关系；`PM_SkillDiamondTemplete::getNextComposeID/getCoin/getTypeID`
    由节点刷新读取，目标行 `coin` 即单次合成金币费用（如 3101→3102 花 10000），
    每 3 个相同材料合成 1 个 `NextID` 目标。`xml/item/item` 上技能宝石的
    `ComposeItemID/ComposeNeedNum` 全是 0，不能从那两列取。
- **服务端实现**：
  - `Catalog` 新增 `SkillStoneProto{id,next_id,pre_id,coin}` 解析
    `xml/item/skillstone`，提供 `FindSkillStone(id)`。
  - 新增 `OnDiamondCombine`：读 `{u16 materialTypeID, u16 count}`，应答单字节
    `u8 status`。查源行与 `NextID` 目标行，缺失或 `NextID==0` 回 2；`count==0`
    回 4；材料不足 `3*count` 回 3；金币不足 `目标coin*count` 回 5；成功后扣
    `3*count` 材料、`目标coin*count` 金币并加 `count` 目标，写回 `SaveRole`，
    失败全量快照回滚回 4。成功推 `PushCurrency` + `PushBagRefresh`；无 schema 改动。
- **测试**：
  - `vertical_slice.py`（新增 4 条，位于脚本末尾）：未知/末端宝石回 2、count=0
    回 4、材料不足回 3 且背包金币不变；3×3101+10000 金币→3102 并出现 0x277D/
    0x2984 推送；金币不足回 5 不动宝石；count=2 扣 6×3101+20000 金币得 2×3102。
  - `persistence_check.py` phase 106（3 条）：拒绝 2/4/3/5 不变；3×3101+10000
    金币→3102 且 `item` 行删除 3101/新增 3102、`role.gold` 15000；SIGKILL 后
    3102 与 15000 金币保留、再次合成缺 3101 回 3、schema v68 保留。

## 26. 切片 21：技能宝石批量合成（`cs_diamond_batch_combine 0x5471` → `0x5472`）

- **反编译依据**：
  - `PM_LayerDiamondCompose::onResetWnd` 过滤 `ItemTemplete Type/SType` 为当前
    页签、且 `getNextComposeID != 0` 的全部背包 `ItemData` 指针加入 `this+0x218`
    向量；`onBatchCompose/onMakeSureBatchCompose` 把每个 `ItemData::getItemUID`
    组成 `std::vector<unsigned long>` 发给 `cs_diamond_batch_combine`。同一
    Type/SType 是一棵以 `PreID=0` 为根、`NextID` 为后继的 3 合 1 链（如
    3101→3102→3201→…→3701，末级与神·变体 NextID=0 不在选中向量内）。
  - `ItemManager::cs_diamond_batch_combine @0x1c95728` 写 `u8 0 + u16 0x5471 +
    u16 count + count×u64 itemUID`；`sc_diamond_batch_combine @0x1c95848` 只读
    `u8 status`。`PM_LayerDiamondCompose::onServerMsgRecv @0x14548c8` 的
    0x5472 分支映射：1 → `0x2392740`「技能宝石批量合成成功」、
    2 → `0x23926b0`「失败，没有对应的目标技能宝石」、
    3 → `0x23926e0`「失败，合成需要的技能宝石不足」、
    4 → `0x2392710`「失败，异常」、5/9 → `0x2392720`「失败，消耗金币不足」、
    8 → `0x2392760`「技能宝石部分合成成功」；客户端预览按根到末级逐级计算
    `(本级数量+上级余量)/3 × 目标coin` 的总金币，金币不足时确认框仍发送原向量，
    由服务端做部分合成并回 8。
- **服务端实现**：
  - 新增 `OnDiamondBatchCombine`：读 `{u16 count, count×u64 itemUID}`，应答单字节
    `u8 status`。校验空/重复/uid 越界/混合链/配置断裂回 4；源或 `NextID` 缺失/
    末级宝石回 2；请求物品不在背包回 3。
  - 以首个 uid 沿 `PreID` 找链根，再沿 `NextID` 展开整条链；仅统计请求中出现的
    uid 数量。按链根向末级逐级做 3 合 1：`available = 本级数量 + 上一级产出`，
    `possible = available/3`，按 `目标行coin` 从 `role.gold` 尽量支付；某一级付不满
    `possible` 时停在该级并把已产出余量落到下一级（不再向上合成）。没有执行任何
    合成时按是否有可合成量回 5（金币不足）或 3（宝石不足）；有执行且被金币截断
    回 8，否则回 1。
  - 应用净变化时仅对请求 uid 的原始数量做 `ConsumeItem`/`AddItem` 差值，产出落在
    未请求的中间级/末级时按增量叠加；改动前快照物品/装备/各 item state/dirty/
    `gold`，`SaveRole` 失败全量回滚回 4。状态 1/8 推 `PushCurrency` +
    `PushBagRefresh`；无 schema 改动。
- **测试**：
  - `vertical_slice.py`（新增 4 条，位于脚本末尾）：空/重复/混合链回 4、未知/
    末级回 2、不足/未拥有回 3 且背包金币不变；3×3101+2×3102 级联成 3201 扣
    60000 金币并推 0x277D/0x2984；金币 15000 时只做根级一步回 8 并留 3×3102+
    5000 金币；金币不足首步回 5 保持 3×3101。
  - `persistence_check.py` phase 107（4 条）：拒绝 4/2/5 不变；SQL 置金币 15000
    后部分成功回 8、落库 3×3102 与 5000 金币；置金币 55000 后 [3102] 合成 3201
    扣 50000 并落库；SIGKILL 后 3201/5000 金币保留、单枚 3201 回 3、schema v68 保留。

## 27. 切片 22：飞机装备加载（`cs_plane_item_equip 0x5B09` → `0x5B0A`）

- **反编译依据**：
  - `TK_SceneLoading::initDataOnFrame` 阶段 2 在 `cs_item_bag`、`cs_item_equip`
    之后立即调用 `ItemManager::cs_plane_item_equip()`；
    `ItemManager::cs_plane_item_equip @0x1c9423c` 只写 `u8 0 + u16 0x5B09`（无参数）。
  - `ItemManager::onServerMsgRecv` 把 `0x296D`（`sc_item_equip`）与 `0x5B0A` 都分发到
    `ItemManager::sc_item_equip @0x1da9a44`，因此 `0x5B0A` 线序与 `0x296D` 一致：
    `u16 count + count × ItemData::ReadFromEquipSteam(b=0)`。客户端随后对既有背包
    `ItemData` 调用 `setItemGerID`、`setItemPos`；飞机装配面板 `PM_LayerPlaneEquipList::setSelectUnit`
    比较 `getItemPos()`（槽位）和 `getItemPlaneID()`（由后续 `0x5B0C` 设置）来判断已装备项。
    故加载时 `0x5B09` 负责恢复飞机装备的槽位 `ItemData+0x48`，`0x5B0C` 才写入 planeID。
  - `PM_PlaneEquipManager::sc_plane_equip_info` 只遍历 `role.karos.plane_equip` 中的
    `{plane_id, slot} -> item_id` 并 `setItemPlaneID`；`ItemData::getUsed()` 在 pos /
    gerID / planeID 任一非 0 时为已使用。该加载请求不应改变持久化状态。
- **服务端实现**：
  - `world.hpp` 新增 `kCmdPlaneItemEquip = 0x5B09`、`kScPlaneItemEquip = 0x5B0A` 与
    `OnPlaneItemEquip`；`frame.hpp` 显式映射 `0x5B09 -> 0x5B0A`；`--self-test` 加映射断言。
  - `OnPlaneItemEquip` 读取 `role.karos.plane_equip`，按 map 顺序（plane_id, slot）过滤：
    slot 1..4、`FindMegaAircraft(plane_id)` 与 `FindPlaneEquipSign(plane_id)` 存在、
    `PlaneEquipItemAvailable`（Type-105 且在背包）；输出 `u16 count` 后每个有效行复用
    `WriteEquipRecord`（uid=item_id、itemID、level、rank、enchant/legend/upStar/exp 等），
    `ger_id=0`、`pos=slot`。无角色时回 `u16 0`。只读不写库，失效行直接跳过（不修改 DB）。
- **测试**：
  - `vertical_slice.py`（新增 1 条，位于脚本末尾）：新账号 0x5B09 回空 0 行；装备
    23201→plane 6 slot 2、23202→plane 7 slot 4 后回 2 条 EquipRecord（uid/itemID/pos/ger=0，
    level=1/rank=0/attrs 空/mini 字段 0，payload 完整消费）；先后 down 后分别回 1 条
    (23202,4) 与 0 条。
  - `persistence_check.py` phase 108（2 条）：装备两件后 0x5B09 回 2 条并核对 DB
    `plane_equip` 行 `(6,2,23201),(7,4,23202)`；SIGKILL 重启后回包仍为两条同记录，
    SQL 额外插入的失效行 `(8,1,999999)` 被过滤且未被删除，schema v68 保持。
- 参见 `M24_GUILD_PLANE.md` §15（飞机装配/改装协议族）。

## 28. 切片 23：专属装备标记与升级（`cs_exclue_equip_flag 0x27A0` → `0x27A1`、`cs_exclue_equip_levelup 0x2985` → `0x2986`）

- **反编译依据**：
  - `PM_LayerExclueEquipLevelup::onEnter` 调用 `cs_exclue_equip_flag`（`0x27A0`，空请求），
    `sc_exclue_equip_flag @0x01382ec8` 读 `u8 flag` 写入 manager `+0x18`；
    `PM_LayerExclueEquipMain::onServerMsgRecv` 在本地为 0 时读取它决定是否弹首次升级提示。
  - `PM_LayerExclueEquipLevelup::sendMsg / ccTouchEnded / tick` 调
    `cs_exclue_equip_levelup(u64 itemUID, u32 costID, u16 count)`，其中 costID 来自
    `getExcluEquipCostID()`（`excluisve_item_id=34100`），count 是本次消耗的 34100
    能量源石个数（客户端按持有量与下一级所需量夹取）；`sc_exclue_equip_levelup`
    只读 `u8 status`（非 0 弹 `"21200025"`）。
  - `xml/ger_exclusive/equip_exp` 400 行给出 star4..7、level 1..100 的
    `max_exp/acc_exp`；`xml/commonconfig` 另有 `excluisve_item_exp=10`。专属装备为
    Type 101..104（各 68 件，Star 4..7、RankMax=100），经验源石 34100 为 Type 19。
- **服务端实现**：
  - `Catalog` 新增 `ExclusiveEquipLevelProto{star,level,max_exp,acc_exp}` 与
    `xml/ger_exclusive/equip_exp` 解析，提供 `FindExclusiveEquipLevel`、
    `ExclusiveEquipMaxLevel`、`ExclusiveEquipCostItem`、`ExclusiveEquipAddExp`
    （commonconfig 缺键时回退 34100/10）。
  - `world.hpp` 新增 `kCmdExclueEquipFlag = 0x27A0`、`kScExclueEquipFlag = 0x27A1`、
    `kCmdExclueEquipLevelUp = 0x2985`、`kScExclueEquipLevelUp = 0x2986` 与状态常量；
    `frame.hpp` 显式映射两条；`--self-test` 加映射断言。
  - `OnExclueEquipFlag`：无参；若角色拥有任一已升级（`item_level>1` 或
    `item_exp>0`）的 Type 101..104 专属装备回 `{u8 1}`，否则 `{u8 0}`；只读不写库。
  - `OnExclueEquipLevelUp`：读 `{u64 itemUID,u32 costID,u16 count}`，回 `{u8 status}`
    （0 成功、1 参数/配置非法、2 非专属装备、3 34100 不足、4 满级、5 保存失败）。
    按 `excluisve_item_exp×count` 累加经验，沿 `equip_exp` 阈值升级并在 100 级封顶到
    末行 `acc_exp+max_exp`；扣 `count` 个 34100，写 `item_level`/`item_exp`，保存前
    快照背包/装备/各 item state 与 dirty，`SaveRole` 失败回滚。成功 pre-push
    `PushBagRefresh(session, true)`（`0x2984`+`0x296D`），使客户端 `ItemData` 先更新再
    收到 `0x2986`；无 schema 改动。
- **测试**：
  - `vertical_slice.py`（新增 3 条，位于脚本末尾）：拒绝 1/1/2/3 且 flag 0/背包不变；
    star4 一颗→level2/exp10、再一颗→level3/exp20、扣 2 颗 34100、0x2984 预推、flag 1；
    star7 一颗停在 level1/exp10（109 acc_exp 曲线）并翻 flag。
  - `persistence_check.py` phase 109（5 条）：拒绝 1/2/3 不写 `item_level`/`item_exp`；
    star4 两次成功 level2/exp10→level3/exp30、落库并推 0x2984；SIGKILL 后 level/exp/
    石头数/flag1 保留且缺料回 3；SQL 置 level100/exp113259 后回 4 不扣石头；再次
    SIGKILL 后 level100/exp113259/flag1 保留、仍回 4、schema v68 不变。

## 29. 切片 24：日常奖励面板（`cs_daily_get_list 0x2AF9` → `0x2AFA`、`cs_daily_draw 0x2AFD` → `0x2AFE`）

- **反编译依据**：
  - `TK_SceneLoading::initDataOnFrame` 调用 `ItemManager::cs_daily_get_list`（空请求），
    客户端 `ItemManager::sc_daily_get_list @0x1d94934` 读 `u16 n` 后逐行读
    `{u8 type, u8 value, u8 isGet}` 写入 `DailyRewardValue` 数组（`ItemManager+0x430`）。
  - `TK_LayerDailyReward` 用 `type==2` 的条目显示每日登录奖励：`value` 是
    `xml/item/reward_daily` 行号（1..30 首月唯一、31..90 为 5 行循环，90 之后回 31），
    `isGet` 0/1 控制领取按钮；29 格表格按 `value + cell` 取后续行（`array[value]` 即次日）。
    `PM_ChampionshipFunctionDialog::hasTitleReward` 检查 `type==1 && isGet==0`，
    `OnClickReward` 发 `cs_daily_draw(1)`；`TK_LayerDailyReward::onCommitClicked` 发
    `cs_daily_draw(2)`。`ItemManager::cs_daily_draw(u8)` 请求体只有一个 type 字节。
  - `ItemManager::sc_daily_draw @0x1d94c1c` 先读 `u8 status`，仅 status==1 时继续读
    `{u8 type, u8 value, u8 isGet}` 并替换同 type 条目；其它 status 只记录
    `Daily reward failed. errcode:%d`。`TK_LayerDailyReward::sc_daily_draw` 仅处理
    status==1 并弹出该 reward 模板的内容，随后以新条目刷新界面。
  - `xml/item/reward_daily` 90 行、每行 2–3 个 `<values type value number>`；
    `xml/item/reward_title` 10 行（`Id` 0..9，type 1 徽章 100..1000）。
- **服务端实现**：
  - `Catalog` 新增 `daily_rewards_` / `title_rewards_` 两个 map 与解析器，提供
    `FindDailyReward` / `FindTitleReward` / `daily_reward_rows` / `title_reward_rows`；
    日志输出 `90 daily-reward rows, 10 title-reward rows`（`reward_title` 的 `Id=0`
    必须保留）。
  - schema v69：`role` 新增 `daily_reward_claimed_day`（上次 type2 领取的本地 YYYYMMDD）、
    `daily_reward_generic_id`（上次领取的 `reward_daily` 行号 0/1..90）、
    `daily_reward_title_mask`（`reward_title` 0..9 领取位图）；v68→v69 条件 ADD COLUMN
    （兼容 v36 回拨 fixture 的重复列检查）；`LoadRoleBy*`/`SaveRole` 读写三列。
  - `OnDailyGetList` 无参；固定返回两条 `{type,value,isGet}`：type1 为 title 行 0
    （`isGet = title_mask & 1`），type2 当日已领返回上次 id + `isGet=1`，否则返回
    下一个 id（0→1、30→31、90→31、其余 +1）+ `isGet=0`。
  - `OnDailyDraw` 读 `{u8 type}`：type1 校验未领且 `reward_title[0]` 存在，授
    `badge=100` 并置位机器；type2 校验当日未领且 `reward_daily[next]` 存在，授该行
    物品/货币/精灵（type 2 精灵复用 `FindAnyGer` 新建 Ger 行，上限 200，并推
    `0x28EA` + `PushGerBookAcquired`）。成功回 `{u8 1, u8 type, u8 value, u8 1}`；
    失败回单字节 `{u8 status}`（2 参数非法、3 当日/已领、4 配表缺失、5 保存失败），
    修改前快照背包/精灵/货币/每日字段与 dirty，`SaveRole` 失败全量回滚；成功先
    pre-push `PushItems`/`PushCurrency`/`PushGersNew` 再回包。
- **测试**：
  - `vertical_slice.py`（新增 2 条，位于脚本末尾）：初始列表 `[(1,0,0),(2,1,0)]`、
    type 0/3 回 2、title 领取回 `(1,(1,0,1))` 且 badge +100、再次回 3 不变；
    day1 领取回 `(2,1,1)`、20001/20002 各 +3、badge +1000、列表变已领、再次回 3。
  - `persistence_check.py` phase 110（7 条）：非法类型 2 与 title 领取/重复 3；day1
    落库 `role=(day,1,1)`；SIGKILL 后 title/day 状态保留且都回 3、schema v69；
    SQL 回拨 day 与 `generic_id=1` 后列表滚到 day2，type2 发精灵 5130 + 20012×2 +
    300 钻石并推 `0x28EA`、DB `ger.type_id=5130`、再领回 3；SIGKILL 后 day2 与精灵/
    钻石保留；`generic_id=30` → 次行 31 与 `generic_id=90` → 31 回绕；schema v69。
- 参见 `M15_LEGACY_SIGN.md`（旧签到是另一套 `0x50DD..0x50E1` 命令，勿混淆）。

## 30. 切片 25：Z 纯晶升阶/精炼（`cs_zequip_advance 0x29C0` → `0x29C1`、`cs_zequip_refine_attr 0x29C2` / `cs_zequip_refine 0x29C4` → `0x29C3`、`cs_zequip_confirm_attr 0x29C5` → `0x29C6`）

- **反编译依据**：
  - `PM_ZEquipManager::cs_zequip_advance @0x1d434fc` 写 `{u64 itemUID, u16 count,
    count×u64 costUID, u64 gerID}`，应答 `sc_zequip_advance @0x1d4361c` 读
    `{u8 status}`：0 成功；1..6 分别显示 `21200139/21200140/21200141/21200142/
    21200143/23000424`。`PM_LayerZEquipUpgrade::onConfirm` 固定传 5 个 costUID
    （`xml/zequip_ger_upgrade` 的 `need_id1=同款纯晶 × need_num1=5`）与
    `getItemGerID`，`onResetWnd` 读 `aim_id/need_idN/need_numN`，金币行
    `need_id2=20007`。
  - `cs_zequip_refine_attr @0x1d42f50` 只带 `{u64 itemUID}`；`cs_zequip_refine
    @0x1d42e58` 带 `{u64 itemUID, u8 slot, u8 count}`，两者都等 `0x29c3`。
    `sc_zequip_refine_attr @0x1d4301c` 读 `{u8 status}`，0 时继续
    `{u64 itemUID, u16 n, n×TK_ZItemAttribute{u8 slotIndex,u8 serverAttr,u32 value},
    u8 oldSlot}`；失败 1..4 显示 `21200136/21200137/21200138/50000038`。候选行的
    `slotIndex` 是 1..10 的选择序号，`oldSlot` 是目标属性槽 1..4
    （`PM_LayerGerZEquipRefineAttr` 的 `onButtonClick2` 取候选 byte 存 `+0x304`）。
  - `PM_LayerGerZEquipRefine::onResetWnd` 用 `ItemData+0x78` 的 4 条属性渲染
    `PM_NodeZEquipAttr`，`onControlButton1/2` 发 `cs_zequip_refine(uid, slot, 1|10)`；
    `PM_LayerGerZEquipGrow::gotoPage(2)` 打开精炼页时调 `cs_zequip_refine_attr`
    恢复未确认的候选。`commonconfig` 给出 `zequip_refine_costid=20134`、
    `zequip_refine_costnum=5`（十连 50）。
  - `cs_zequip_confirm_attr @0x1d432d4` 写 `{u64 itemUID, u8 choice}`，应答
    `0x29c6 {u8 status}`：0 成功；1/2 分别显示 `21200134/21200135`；choice 0
    是取消（`onControlButton2` 传 0）。
- **服务端实现**：
  - `Catalog` 新增 `xml/zequip_ger_upgrade`（9 行）解析与 `FindZEquipUpgrade`，
    `commonconfig` 读取 `zequip_refine_costid/costnum`，日志输出
    `9 z-equip upgrade rows, refine cost item=20134 x5`。
  - schema v70：`item_z_attr(role_id,item_id,slot,attr_type,attr_value)` 保存已确认的
    槽位覆盖；`item_z_refine(role_id,item_id,slot,choices)` 保存待确认候选（文本
    `idx:type:value;...`）；`SaveRole` 事务内整表重写，`LoadRoleBy*` 读回并清理无主行。
  - Type-95 纯晶沿用 Type-94/105 的 `WriteItemBag` 拆份行（每份 1-count 行，
    `PlaneCopyUid` 合成 uid），并在 `WriteItemRecord`/`WriteEquipRecord` 的
    attributeCount 处写入 4 条 `(slot, serverAttr, value)`（槽 1..4 各有确定性的
    默认属性；XML 配表没有随机范围，默认值按 itemID/star/slot 推导，精炼确认后以
    DB 覆盖值替换对应槽）。
  - `OnZEquipAdvance` 校验 Type-95 目标、`need_num1` 个同款 costUID、
    `1 + need_num1` 份持有量（17401 共 6 份）与 `need_num2` 金币（20007→role.gold），
    状态 0/1 非法/2 材料不符或不足/3 金币不足/4 存在未确认精炼/5 保存失败/6 参数错；
    成功后消耗并发放 `aim_num` 个 `aim_id`，把装备行与已精炼槽位覆盖迁移到新 itemID，
    快照回滚失败，成功 pre-push 0x2984（+0x296D）与 0x277D/0x277F/0x27C3。
  - `OnZEquipRefineAttr` 无待确认时回 `{0,u64 item, u16 0, u8 0}`，有待确认时回放
    `choices` 与旧槽；`OnZEquipRefine` 校验 slot 1..4、count 1/10、无 pending、
    材料 `20134 × costnum × count`，生成 1/10 条候选（首字节为 1..N 选择序号），
    存 `item_z_refine` 并 pre-push 0x2976，状态 0/1 非法物品/2 槽位或状态非法/3
    材料不足/4 保存失败；`OnZEquipConfirmAttr` choice 0 清 pending 回 0，
    choice 1..N 把对应候选写入 `oldSlot`、清 pending 并 pre-push 0x2984，状态 0/1
    非法选择或待确认/2 保存失败。
- **测试**：
  - `vertical_slice.py`（新增 8 条，位于脚本末尾）：默认四槽属性与 0x29C2 空 pending；
    非法物品/槽/次数/确认不扣材料；单次精炼扣 5 颗、候选 1 回放、二次精炼被 pending
    挡住；确认写入槽 1 并 pre-push 0x2984；十连扣 50 颗、十候选 1..10；确认第 10 条
    写槽 1、缺料回 3；choice 0 取消不改属性；升阶拒绝 1/2/2/3；补给 10,000,000 金币
    后 17401×6→17501×1、金币扣净、保留精炼槽 1 覆盖并 pre-push 0x2984。
  - `persistence_check.py` phase 111（7 条）：初始四槽与拒绝码；单次精炼/确认落库；
    十连候选经 SIGKILL 仍由 0x29C2 回放并确认写入 `item_z_attr`；再次 SIGKILL 槽 1
    保留且缺金币升阶回 3；补金币后 17401×6+10,000,000→17501、覆盖迁移到新 itemID
    且 `item_z_attr` 重键；最终 SIGKILL 后 17501 与属性保留、重放升阶回 1、schema v70。
  - 同步修正测试解析器：`vertical_slice.py`/`persistence_check.py` 的背包与
    `sc_item_equip` 读取均跳过真实 `attributeCount` 行（不再假设恒为 0），Type-95
    拆份行与属性记录不再打乱后续行。
- 参见 `M7_PERSISTENCE.md`（v70 `item_z_attr`/`item_z_refine`）。

## 31. 切片 26：阵型装备洗炼（`cs_formationequip_refine_attr 0x46B7` / `cs_formationequip_refine 0x46B9` → `0x46B8`、`cs_formationequip_confirm_attr 0x46BA` → `0x46BB`）

- **反编译依据**：
  - `PM_FormationEquipManager::cs_formationequip_refine_attr` 只写
    `{u64 itemUID}`；`cs_formationequip_refine` 写 `{u64 itemUID, u8 slot,
    u8 count(1|10)}`，两者都等 `0x46b8`。`sc_formationequip_refine_attr` 读
    `{u8 status}`，成功时继续 `{u64 itemUID, u16 n, n×TK_ZItemAttribute{u8 idx,
    u8 serverAttr, u32 value}, u8 oldSlot}`；候选行的 `idx` 是 1..10 选择序号，
    `oldSlot` 是目标属性槽 1..N。
  - `PM_LayerFormationEquipRefine::onResetWnd` 用 `getAttrPoolID/getAttrMin/
    getAttrMax` 按 (SType, Star, 槽位) 渲染属性；`onControlButton1/2` 校验
    `formationequip_refine_costid/formationequip_refine_costnum` 后发
    `cs_formationequip_refine(..., 1|10)`；`onServerMsgRecv` 匹配 `0x46bb` 并创建
    `PM_LayerFormationEquipRefineAttr`。该面板 `onConfirm` 发
    `cs_formationequip_confirm_attr {u64 itemUID, u8 choice}`，choice 0 取消，
    choice 1..N 确认候选到 `oldSlot`。
  - `xml/formation/formation_slot` 28 行给出 (SType 1..4, Star 1..7) 的槽位池
    （槽位数 = Star）；`xml/formation/formation_poor` 16 个池给出
    `(attr, min_val, max_val)` 候选；`commonconfig` 给出
    `formationequip_refine_costid=20325`、`formationequip_refine_costnum=5`
    （十连 50）。`xml/item/item` Type 106 = 阵型宝石（如 14101/14201，
    SType 1..4、Star 决定槽数）。
- **服务端实现**：
  - `Catalog` 新增 `FormationEquipSlotProto` / `FormationEquipPoolAttrProto` /
    `FormationEquipAttrPoolProto`，解析上述两表与 `commonconfig` 成本，日志输出
    `%zu formation-equip slots, %zu attr pools, refine cost item=20325 x5`。
  - schema v71：`item_formation_attr(role_id,item_id,slot,attr_type,attr_value)`
    保已确认槽位覆盖，`item_formation_refine(role_id,item_id,slot,choices)`
    保待确认候选（`idx:type:value;...`）；`SaveRole` 事务内整表重写，
    `LoadRoleBy*` 读回并清理无主/非法行，失败快照回滚。
  - Type-106 阵型宝石在 `WriteItemRecord`/`WriteEquipRecord` 的 attributeCount
    处输出 Star 条 `(slot, serverAttr, value)`；无 DB 覆盖时按 itemID/SType/Star/
    slot 从池范围确定性取值，确认后以覆盖值替换对应槽。
  - `OnFormationEquipRefineAttr` 无 pending 回 `{1,u64,0,0}`，pending 时回放候选
    与旧槽；`OnFormationEquipRefine` 校验 Type-106、slot 在 1..Star、count 1/10、
    无 pending，扣 `20325 × costnum × count`，按槽位池生成 1/10 条候选存
    `item_formation_refine` 并 pre-push 0x2976；状态 1 成功/2 非法物品/3 槽位或
    状态非法/4 材料不足/5 保存失败。`OnFormationEquipConfirmAttr` choice 0 清
    pending，choice 1..N 写 `item_formation_attr` 覆盖 `oldSlot` 并清 pending，
    成功 pre-push 0x2984；状态 1 成功/2 非法选择/3 保存失败。
- **测试**：
  - `vertical_slice.py`（新增 6 条，位于脚本末尾）：Type-106 14201 两条默认属性
    与空 pending；非法物品/槽/次数/确认不扣 20325；单次精炼扣 5 颗、候选回放、
    pending 冲突与确认写槽 2；十连扣 50 颗生成 10 条候选；确认第 10 条写槽 2、
    缺料回 4；choice 0 取消保留当前属性。
  - `persistence_check.py` phase 112（6 条）：初始双属性与拒绝码；单次精炼/确认落库；
    十连候选存 `item_formation_refine`；SIGKILL 后 0x46b7 回放候选、确认 choice10
    写 `item_formation_attr` 并清 pending、schema v71；第二次 SIGKILL 槽 2 保留且
    缺料回 4；回拨 v70 fixture 删除两表后启动自动迁移回 v71 并重建两表。
- 参见 `M7_PERSISTENCE.md`（v71 `item_formation_attr`/`item_formation_refine`）。

## 32. 切片 27：ItemManager 残留取证与冻结（`cs_item_compound 0x2987` / `cs_item_use_info 0x298D`）

- **反编译依据**：
  - `ItemManager::cs_item_compound @0x1c942fc`（size 208）写
    `{u8 0, u16 0x2987, u16 itemID}`，期望应答 `0x2988`；静态调用图
    `callers=0`，客户端 `ItemManager::onServerMsgRecv` 只把 `0x2988` 路由给
    `sc_item_compound`，没有任何请求构造点。
  - `ItemManager::sc_item_compound @0x1cafb24`（size 1128）按 `u8 status==1`
    后读 `u16 itemID`，用 `ItemTemplete::getComposeNum` 与背包数量比较；
    相等删堆、不足转入旧 Type 20..23 分支（返还 0x5295..0x529a 装备箱），
    大于则按 `count - composeNum` 回写。
  - `ItemManager::cs_item_use_info @0x1c93e98`（size 192）无参写 `0x298d`，
    唯一调用点 `TK_SceneLoading::initDataOnFrame`；期望应答 `0x298e`。
    `sc_item_use_info @0x1c93f58`（size 356）读
    `{u16 count, count × {u16 itemTID, u8 lastTime}}`，按 `itemTID` 找
    `PM_UseItemRule` 并调用 `setLastTime`，不读写服务端角色状态。
- **配表与入口取证**：
  - v9.7.1 `xml/item/item` 共 5,943 行，`ComposeItemID` 与 `ComposeNeedNum`
    全部为 `0`（各 5,943/5,943）；`sc_item_compound` 依赖的旧 Types
    4..17、20..23、25..32 在配表中均为 0 行，无法进入有效合成路径。
  - 客户端 `ItemManager` 构造时的 `initUseItemLastTimes @0x1d991fc` 已读取
    `xml/item/Item_UseTimes.xml`；该静态表共 15 行（id 20009..30012，type 1..7）。
    启动后 `cs_item_use_info` 只用于服务端覆盖客户端内存 lastTime；服务端没有
    per-role 使用次数/冷却字段，`cs_item_use 0x2979` 也不依赖或更新该值，
    因此无服务端覆盖需求。
- **冻结结论**：
  - `0x2987` 属于无调用点且配表不成立的死协议；`0x298D` 属于客户端启动静态表
    自足、无服务端状态可覆盖的协议。两项均不写空 handler，保持既有 generated
    stub 并登记到 `M54_CLOSURE_SCOPE.md` §6 延期/不可达/死协议清单。
  - 无代码改动、无 schema 迁移、无状态写入，`vertical_slice` 仍 **524 PASS**、
    `persistence_check` 仍 **422 PASS**、`stub_report --no-log` 仍 **329 implemented /
    927 stubs**；参见 `M7_PERSISTENCE.md`。

## 33. 切片 28：Alpha 精灵（`cs_alphaGer_bagList 0x48A9` / `cs_alphaGer_attr 0x48AD` / `cs_alphaGer_up_fight 0x48B1` / `cs_alphaGer_down_fight 0x48B3`）

- **命令号与入口**：
  - `PM_AlphaGerManager` 四条请求与应答：`0x48a9 → 0x48ab`（+2，非默认 +1）、
    `0x48ad → 0x48ae`、`0x48b1 → 0x48b2`、`0x48b3 → 0x48b4`；均已在
    `include/pkq/frame.hpp` 的 `ResponseCommandFor` 显式登记。
  - `TK_SceneLoading::initDataOnFrame` 启动期调用 `cs_alphaGer_bagList`；
    `TK_TeamData::cs_ger_standup` 先调用 `cs_alphaGer_up_fight`，返回 0 才回落
    `0x28a7 cs_ger_standup`。`sc_alphaGer_bagList`/`sc_alphaGer_attr` 本体为薄壳，
    真实解析分别在 `TK_GerManager::sc_alphaGer_bagList` 与 `TK_TeamData`/
    `PM_DataHelper` 的 alpha 属性路径（`serverAlphaAttrToClientAttr` 下标码制
    0x65/0x66 对应 101/102）。
- **线序与实现**：
  - `0x48A9 → 0x48AB`：无参；应答 `{u16 count, count × copyAlphaData 行}`。
    只输出 `star == 8` 的 Alpha 精灵（`xml/supergeneral` 38010 等），避免客户端
    `copyAlphaData` 把普通精灵的 awake/intelligence 状态清空。行布局：
    `u64 gerUID, u16 typeID, u16 quality(=star), u16 level, u64 fightPower 高位 0,
    u64 fightPower, u64 exp, u32 skinID=0, u16 attrCount, (u16 attrId, u64 value)×N,
    u16 breakLevel=0, u16 extraCount=0, u64 enormousExp=0, u32 enormousLevel=0,
    u8 enormousSkin=0`；属性寄存器当前输出 101 攻击 / 102 生命（值与
    `MakePlayerActor` 一致的 `attack`/`hp`；`fightPower = attack*2 + hp` 为近似值，
    客户端会自行重算）。
  - `0x48AD → 0x48AE`：请求 `{u64 gerUID, u8 mode}`，应答回显 `{u64 gerUID,
    u8 mode, u16 attrCount, ...}`；仅当目标为本人拥有的 8 星 Alpha 精灵且
    `mode` 为 1 或 2 时返回 101/102 两行，否则 `attrCount=0`。
  - `0x48B1 → 0x48B2`：请求 `{u64 gerUID, u8 pos, u8 mode}`（队伍上阵 `mode=1`），
    应答 `{u8 status, u64 gerUID, u8 pos, u8 mode}`。校验 8 星精灵、`mode==1`、
    `pos` 在 `1..kFormationSlots` 且不超过 `FormationSlotLimit()`；成功复用
    `Role::formation` 的 `SetFormationSlot` 并 `SaveRole`，失败全量回滚。
    状态 `0` 成功 / `1` 非法精灵或 mode / `2` 槽位非法 / `3` 保存失败。
  - `0x48B3 → 0x48B4`：请求 `{u64 gerUID, u8 mode}`，应答 `{u8 status, u64 gerUID,
    u8 mode}`；按 `FormationGerAt(slot)==ger->id` 找到槽位后清空并
    `SaveRole`（失败回滚）；状态 `0` 成功 / `1` 非法精灵或 mode / `2` 未上阵 /
    `3` 保存失败。
  - 不新增 schema（仍 v71）：阵型位直接持久化在既有 `role_formation`；enormous
    经验/等级/皮肤当时因服务端暂无该状态统一输出 0（切片 30 已改为真实持久化值）。
- **测试与验证**：
  - `vertical_slice.py` 新增 4 条（共 528 PASS）：正常精灵过滤与 38010 行字段、
    101/102 属性与未知 uid 空行、拒绝路径不改变阵型、上阵/换位顶替/下阵清空及
    `0x28AC` 位置列表联动。
  - `persistence_check.py` 新增 phase 113（共 427 PASS，5 条）：拒绝路径不落库、
    上阵槽 2 写 `role_formation`、SIGKILL 保 uid/属性/槽 2 与换槽 1 顶替、
    再 SIGKILL 下阵删行且二次下阵回 2、最终 SIGKILL 保留 38010 且 schema 仍 v71。
  - `stub_report --no-log`：**333 implemented / 923 stubs**（较切片 27 减少 4 条）；
    build / `--self-test` / ctest 全绿。

## 34. 切片 29：Alpha 精灵升级取证与冻结（`cs_alphaGer_level_up 0x48B5`）

- **反编译依据**：
  - `PM_AlphaGerManager::cs_alphaGer_level_up @0x12ad69c`（size 204）写
    `{u8 0, u16 0x48b5, u64 param_1}`，期望应答 `0x48b6`；静态调用图
    `callers=0`，全 readable 检索仅见定义与 `RegisterProto`/`UnRegisterProto`
    注册应答 `0x48b6`，没有任何 UI/启动/业务路径调用请求构造。
  - `PM_AlphaGerManager::sc_alphaGer_level_up @0x12ade34`（size 56）仅
    `ReadUINT64(this+0x38)` 与 `ReadUINT16(this+0x42)`；不调用 `TK_Message`、
    不做通知、不修改 `GerData`/`TK_GerManager`，也没有任何 getter 或 UI 消费
    `this+0x42` 字段。`PM_AlphaGerManager::onServerMsgRecv` 注册 `0x48b6`
    仅出于与 `RegisterProto` 对称的完整路由。
- **配表与入口取证**：
  - 配表存在 `xml/alpha_ger_equip/alphager_exp`（600 级 `level/exp`），但
    `0x48B5` 请求只有一个 `u64`（`gerUID` 疑似）且无升级材料/道具/数量字段；
    响应也不携带经验/等级/状态变化，无法构成真实升级扣费与持久化闭环。
  - 现有 Alpha 精灵升级材料/经验改动走 `0x48C7 cs_alphaGer_up_enormous_exp`
    （`PM_NodeAlphaGerEnormous::endTouch` 调用，callers=1）；`0x48B5` 无入口，
    也不在 `TK_SceneLoading::initDataOnFrame` 或任意面板回调中出现。
- **冻结结论**：
  - `0x48B5` 属于无调用点、无入口、响应无状态效果的残留死协议；不写空 handler，
    保持既有 generated stub 并登记到 `M54_CLOSURE_SCOPE.md` §6。
  - 无代码改动、无 schema 迁移、无状态写入，`vertical_slice` 仍 **528 PASS**、
    `persistence_check` 仍 **427 PASS**、`stub_report --no-log` 仍 **333 implemented /
    923 stubs**；参见 `M7_PERSISTENCE.md`。

## 35. 切片 30：Alpha 精灵巨化经验（`cs_alphaGer_up_enormous_exp 0x48C7`）

- **反编译依据**：
  - `PM_AlphaGerManager::cs_alphaGer_up_enormous_exp @0x12ae9e0` 写
    `{u8 0, u16 0x48c7, u64 gerUID, u16 materialTID, u16 count}`；唯一调用点
    `PM_NodeAlphaGerEnormous::endTouch @0x1a40030` 要求节点已激活（`+0x260`）、
    累计点击次数（`+0x238`）非 0 且 `gerUID`（`+0x240`）非 0，并登记 `0x48c8`
    应答回调。
  - `PM_NodeAlphaGerEnormous::onceTouch @0x1a40780` 累积点击次数并用
    `getPM_AlphaGerEnormousExpByID(level+1)` 计算下一级经验段，调用 `setNum`/
    `addParticle` 更新巨化面板。
  - `PM_AlphaGerManager::sc_alphaGer_up_enormous_exp @0x12b0494` 读
    `{u64 gerUID, u8 status}`；`status=0` 静默，`1..5` 分别走 `TK_Message::showMessage`
    五条文案（1 精灵不存在 / 2 配置错误 / 3 已达等级上限 / 4 精灵与物品不匹配 /
    5 道具不足）。
  - `PM_AlphaGerManager::sc_alphaGer_update @0x12ad8f4` 是空壳；真实解析在
    `TK_GerManager::sc_alphaGer_update @0x1face94`：先读 `u8 status`，为 1 时读
    `u64 gerUID` 并调用 `GerData::copyAlphaData @0x1fa6e58` 与 `updateGerData`，
    再同步排行/训练师数据。`GerData` 的巨化字段为 `+0x1b8 enormousExp(u64)`、
    `+0x1c0 enormousLevel(u32)`、`+0x1c4 enormousSkin(u8)`，尾部三个字段即
    `copyAlphaData` 输出。
- **配表与语义**：
  - `xml/alphager_enormous/enormous_exp` 153 行（1..150 级累积经验，150 级
    20232050）；`enormous_materials` 9 种 Alpha 类型 38010..38090 每类 3 档材料
    （33115/33116/33117 等，经验 500/2000/10000）；`enormous_attr` 为 101 攻击 /
    102 生命等成长值，`enormous_skill`/`enormous_skin` 为客户端展示用表；
    `xml/commonconfig` 有 `enormous_max_level=150`、`enormous_unlocked_level=50`、
    `enormous_max2_level=100`。
  - 服务端按 `EnormousMaxLevel` 与 `EnormousExpForLevel` 封顶并换算等级；
    `enormous_attr`/`enormous_skill` 由客户端自行读表展示，`enormous_skin` 服务端
    只保留/回传持久化字段，不在此协议改写。
- **实现**：
  - Catalog 新增 `EnormousExpProto` / `EnormousMaterialProto`，解析
    `enormous_exp` 与 `enormous_materials`，提供 `EnormousMaxLevel()`、
    `FindEnormousMaterial(item_id)`、`EnormousExpForLevel(level)`、
    `EnormousLevelForExp(exp)`；日志输出
    `%zu enormous exp rows, %zu enormous materials, max level=%u`。
  - schema v72：`ger` 表新增 `enormous_exp INTEGER NOT NULL DEFAULT 0`、
    `enormous_level`、`enormous_skin`，v71→v72 用 `PRAGMA table_info(ger)` 守卫
    条件 ADD COLUMN；`Ger` 增加对应三字段，`LoadGers`/`SaveGers` 读写并钳制负值。
  - `WriteGerAlphaSnapshot` 拆出 `WriteGerAlphaData`，`0x48AB` 与新 `0x48B0`
    推送共用尾部 `{u64 enormousExp, u32 enormousLevel, u8 enormousSkin}`，改为输出
    真实持久化值。
  - `OnAlphaGerUpEnormousExp` 输入 `{u64 gerUID, u16 materialTID, u16 count}`，
    校验顺序：1 精灵不存在/非本人 Alpha、2 配置缺失、3 已达
    `enormous_max_level`、4 材料 `ger_type_id` 与精灵类型不匹配、5 `count==0`
    或库存不足、6 存档失败；成功时 `newExp = min(maxExp, oldExp + material.exp *
    count)`、`newLevel = EnormousLevelForExp(newExp)`，扣材料、写三字段并
    `SaveRole`，失败快照全量回滚。应答 `{u64 gerUID, u8 status}`。
  - 成功 pre-push `0x48B0 {u8 1, u64 gerUID, copyAlphaData body}` 与
    `PushItemCounts({materialTID})`（触发 `0x2976`/`0x297B`）；`frame.hpp`
    `ResponseCommandFor` 显式登记 `0x48C7 → 0x48C8`。
- **测试与验证**：
  - `vertical_slice.py` 新增 3 条（共 531 PASS）：1/1/2/4/5/5 拒绝码且无 `0x48B0`
    与库存变化；2×33115 → exp1000/level2 并收到 `0x48B0` + `0x2976`；最后
    33115 → exp1500/level2 并删堆 `0x297B`，2024×33117 封顶 20232050/level150，
    再升返回 status 3。
  - `persistence_check.py` phase 114（4 条，共 431 PASS）：拒绝路径 DB/背包不变；
    2×33115 后 `ger` 三列为 `(1000,2,0)`、材料余 1、`user_version=72`；SIGKILL
    后 1000/2 保留且最后 33115 归零删行；2024×33117 封顶并二次/三次 SIGKILL
    保留、再升回 3；回拨 v71 `ger` fixture 无三列启动自动迁移到 v72 且旧行读回
    0/0/0。
  - `stub_report --no-log`：**334 implemented / 922 stubs**（较切片 29 减少 1 条）；
    build / `--self-test` / ctest 全绿。
- 参见 `M7_PERSISTENCE.md`（v72 `ger` 三列与迁移）。

## 36. 切片 31：Alpha 神装背包列表（`cs_alphaEquip_bagList 0x490D → 0x4910`）

- **反编译依据**：
  - `PM_AlphaGerManager::cs_alphaEquip_bagList @0x12ade6c`（callers=1，唯一调用点
    `TK_SceneLoading::initDataOnFrame`）无参写 `0x490d`；应答
    `0x4910` 在 `PM_AlphaGerManager::onServerMsgRecv` 路由到薄壳
    `sc_alphaEquip_bagList @0x12aead8`（只读 `u16`），同时
    `ItemManager::onServerMsgRecv @0x1db01c0` 也把 `0x4910` 路由到
    `ItemManager::sc_alphaEquip_bagList @0x1dab460` 做完整解析。
  - `ItemManager::sc_alphaEquip_bagList` 读 `{u16 n, n × (u64 uid +
    ItemData::ReadFromAlphaEquipSteam(buf, true))}`；行内 `ReadFromAlphaEquipSteam
    @0x1da9418` 依次读 `u16 itemID, u16 level, u64 exp, u8 rank, u64 gerID, u8 pos,
    u64 worldRankTeamGerID, u8 worldRankTeamPos, u16 attrCount + (u16 serverAttr,
    u64 value)×N, u16 diamondCount + TK_ItemDiamond::Read(u8,u64)×N,
    u16 alphaRank, u16 alphaRankAttrCount + (u16,u64)×N,
    u16 alphaSoulID, u16 soulAttrCount + (u16,u64)×N,
    u16 miniNature, u16 miniLevel, u64 miniExp`。
  - `xml/item/item` 的 Type 125..130 六件神装带 `<Attribute>` 子行（如 40001
    Type 125 `101=750,103=25`；40003 Type 126 `102=7500,104=35`），Type 131..136
    改造芯片无属性；`ItemManager::updateSubArray` 把 `0x7d..0x88`（125..136）统一
    归入 Alpha 神装分桶。
- **实现**：
  - `Catalog` 的 `ItemProto` 新增 `AttributeProto{type,value}` 列表；`xml/item/item`
    解析从只读 `<Item ...>` 开标签改为按块扫描，读取嵌套 `<Attribute>`（自闭合
    `<Item/>` 仍兼容），`--self-test` fixture 校验 33107 两条属性与 33108 空属性。
  - `WriteAlphaEquipData` 输出 `ReadFromAlphaEquipSteam` 的 uid 后整段字段：基础属性取
    物品模板 `<Attribute>`（服务端/客户端属性码一致，101..116 为恒等映射），
    等级/经验/品阶来自既有 `item_level`/`item_exp`/`item_rank` 状态，装备归属
    来自 `role.equips`；尚未持久化的钻石、Alpha 阶位/魂、迷你形态尾部输出空列表/0。
  - `OnAlphaEquipBagList` 只筛选 `Type 125..136` 且背包中存在的物品，输出
    `{u16 count, count × (u64 itemID + body)}`；只读、不写库，无 schema 迁移（仍 v72）。
  - `frame.hpp` `ResponseCommandFor` 显式登记 `0x490D → 0x4910`（+3 例外），
    `src/main.cpp` self-test 断言该映射与 item 属性解析。
- **测试与验证**：
  - `vertical_slice.py` 新增 1 条（共 532 PASS）：空账号回 0 行；领取 40001/40003/41001
    后只返回这 3 行（不含新手普通物品），40001 属性 `[(101,750),(103,25)]`、40003
    属性 `[(102,7500),(104,35)]`、41001 无属性，等级 1/exp0/rank0、未装备、
    钻石/Alpha 阶位/魂/迷你尾部全 0 且帧恰好耗尽。
  - `persistence_check.py` phase 115（2 条，共 433 PASS）：验证背包 3 件神装返回行与
    `item` 持久化行；SIGKILL 后 `0x4910` 仍返回同样 3 行与属性且 schema 保持 v72。
  - `stub_report --no-log`：**335 implemented / 921 stubs**（较切片 30 减少 1 条）；
    build / `--self-test` / ctest 1/1 / `skill_coverage --no-aux --self-check` 全绿。
- 参见 `M7_PERSISTENCE.md`（phase 115，无 schema 变更）。

## 37. 切片 32：Alpha 神装镶嵌芯片（`cs_alphaEquip_inlay_diamond 0x4913 → 0x4914`）

### 反编译 / 配表取证

- `PM_AlphaGerManager::cs_alphaEquip_inlay_diamond @0x12adf28`（248 bytes，callers=1
  `PM_NodeAlphaEquipItemUnit::onButtonClick1 @0x1a3e984`）写请求体
  `{u64 equipUID, u8 slot, u64 diamondUID}`（`WriteUINT8(0), WriteUINT16(0x4913),
  WriteUINT64, WriteUINT8, WriteUINT64`），并把应答命令设为 `0x4914`。
  调用点按 `ItemData+0x2f8` 槽位分支：`0x27..0x2c` 为神装本体的六个装备槽，
  `0x2d..0x2f` 为神装上的三个芯片槽，`PM_LayerGeneralItemList::getDiamondEquipUID`
  与 `getItemPos` 分别给出目标装备与芯片 UID。
- `PM_AlphaGerManager::sc_alphaEquip_inlay_diamond @0x12aec9c`（1400 bytes）挂在
  `PM_AlphaGerManager::onServerMsgRecv` 的 `0x4914` 分支，固定读六个字段：
  `u8 status`（`this+0x20`）、`u64 equipUID`（`+0x18`）、`u8 slot`（`+0x21`）、
  `u64 diamondUID`（`+0x28`）、`u64 oldDiamondUID`（`+0x30`）、
  `u64 oldEquipUID`（栈上 `local_18`）。仅 `status == 0` 时执行客户端状态同步：
  从 `oldEquipUID` 的芯片列表（`ItemData+0x88`）删掉 `diamondUID`；在目标装备的同
  列表中按 `slot` 找到旧芯片并清其 `ItemData` 的 `gerID` / `worlRankTeamGerID`，
  再把该槽 `diamondUID` 换成新芯片；最后把目标装备的 `gerID` / `worlRankTeamGerID`
  复制到新芯片的 `ItemData`。`status == 1/2` 用 `TK_Message::showMessage` 提示，
  其它非零值不同步。
- `TK_ItemDiamond::Read @0x1d91894` 为 `u8 slotIndex` + `u64 diamondUID`；客户端
  `ItemData::ReadFromAlphaEquipSteam`（切片 31 已对齐）按
  `u16 count + count × (u8 slot, u64 diamondUID)` 读取芯片列表。
- `xml/diamond_choose`（TSV `equip / diamond1`）给出六条唯一映射：
  `125→131, 128→132, 126→133, 127→134, 129→135, 130→136`；
  `xml/item/item` 中 Type 125..130 是神装、131..136 是改造芯片。
  `xml/item/diamond_quality` 的 id/star 只影响强化成本，不影响本切片槽位合法性。

### 实现

- `Role` 新增 `item_alpha_diamonds`：`equip_item_id -> array<u32, 3>`
  （槽位 `0x2d..0x2f`，`0` 表示空），`AlphaEquipDiamondAt / AlphaEquipDiamondOwner /
  SetAlphaEquipDiamond` 维护“一个芯片全局只在一个槽”并清空空行；
  `Role::ConsumeItem` 在整栈耗尽时同步删除对应装备行与引用该芯片的槽位
  （与既有装备状态清理一致）。
- `Catalog` 解析 `xml/diamond_choose` 到 `alpha_diamond_choose_`，提供
  `AlphaDiamondTypeForEquip(type)` / `alpha_diamond_choose_count()`。
- schema v73 新增幂等表 `item_alpha_diamond(role_id, equip_item_id, slot,
  diamond_item_id)`，主键 `(role_id, equip_item_id, slot)` + 唯一约束
  `(role_id, diamond_item_id)`；`SaveItemAlphaDiamonds` 在 `SaveRole` 同一事务内
  DELETE + INSERT 全表，`LoadItemAlphaDiamonds` 清理越界槽位、无主/自引用/重复芯片
  行并标脏；v72→v73 用 `CREATE TABLE IF NOT EXISTS`。
- `World::OnAlphaEquipInlayDiamond`：请求校验顺序为装备存在且 Type 125..130 →
  槽位 `0x2d..0x2f` → 芯片存在且 Type 131..136 → 芯片类型匹配
  `AlphaDiamondTypeForEquip(装备Type)`；状态 `0` 成功、`1` 非法装备/槽位、`2` 非法芯片/
  类型不匹配、`3` 保存失败（内存快照回滚）。应答固定输出
  `{u8 status, u64 equipUID, u8 slot, u64 diamondUID, u64 oldDiamondUID,
  u64 oldEquipUID}`；`oldDiamondUID` 是目标槽原芯片，`oldEquipUID` 是请求芯片原先
  所在的装备（未镶嵌时为 0）。
- `WriteAlphaEquipData`（`0x4910` 背包列表）改为输出神装三个槽位中的真实芯片
  `(slot, diamondUID)` 行；已镶嵌芯片自身的 ItemData 行在装备处于 `role.equips`
  时继承该装备的 `gerID/pos`，未装备或未镶嵌为 0/0。
- `frame.hpp` `ResponseCommandFor` 显式登记 `0x4913 → 0x4914`。

### 验证

- `vertical_slice.py` 新增 1 条（共 **533 PASS**）：账号 `s32ae32` 领取
  40001/40003 与 41001/41007/41003；验证非神装装备、越界槽 `0x30`、缺失装备回 1，
  缺失芯片、剑/盾芯片类型互换回 2 且不改状态；成功镶嵌 41001→40001 槽 `0x2d`、
  同槽替换 41007（回显 oldDiamond=41001）、移槽 `0x2e`（回显 oldEquip=40001）、
  40003 槽 `0x2f` 镶 41003；最后用 `cs_item_up_equip 0x2973` 把 40001 装到精灵
  槽位 `0x27`，断言 `0x4910` 中剑与已镶芯片都带该 gerID/pos，另一枚未镶嵌芯片保持 0。
- `persistence_check.py` phase 116（3 条，共 **436 PASS**）：真实落库
  `item_alpha_diamond` 两行、拒绝路径不写库；SIGKILL 后 `0x4910` 两枚芯片仍在且
  DB 行与 schema v73 保持；随后删除该表并回拨 `PRAGMA user_version=72` 启动，
  断言自动迁移重建空表、`item` 行仍保留、`0x4910` 回 4 件无芯片。
- `src/main.cpp` self-test 增加 `ResponseCommandFor(0x4913)==0x4914` 断言与
  `xml/diamond_choose` 六行 fixture，并断言六个映射与未知 Type 返回 0。
- `stub_report --no-log`：**336 implemented / 920 stubs**（较切片 31 减少 1 条）。

- 参见 `M7_PERSISTENCE.md`（v73 `item_alpha_diamond`、phase 116）。

## 38. 切片 33：Alpha 神装上装（`cs_alphaEquip_up_equip 0x4915 → 0x4916`）

### 反编译 / 配表取证

- `PM_AlphaGerManager::cs_alphaEquip_up_equip @0x12ae020`（600 bytes，callers=5：
  `ItemManager::cs_item_up_equip`、`PM_NodeAncientMythDetail::onEquip/onRelpace`、
  `PM_WorldRankMatchManager::cs_largefight_item_up_eqiup`、
  `PM_NodeAlphaEquipItemUnit::onButtonClick1`）写固定请求
  `{u64 gerUID, u8 pos, u64 itemUID, u8 mode}`（`WriteUINT8(0), WriteUINT16(0x4915),
  WriteUINT64, WriteUINT8, WriteUINT64, WriteUINT8`），应答命令设为 `0x4916`。
  客户端只放行三种物品：`Type 125..130`（神装本体）、`Type 139`（AncientMyth
  未知图腾 R..）与 `Type 142`（EX 迷你装备）；`131..136` 芯片及其它类型直接
  `return 0` 不发送。`ItemManager::cs_item_up_equip` 包装时 mode 固定为 `1`。
- 槽位范围来自客户端常量与面板循环：`Type 125..130` 映射神装本体六槽
  `0x27..0x2c`（`pos = type - 125 + 0x27`）；`Type 139` 走
  `PM_LayerAncientMythMain::setCurrentGerPos/refreshAttrList` 的 `0x30..0x32`；
  `Type 142` 走 `PM_LayerMainMiniEquip::onResetWnd` 的 `0x36..0x41` 十二槽
  （等于 `kMaxSpiritEquipPos = 0x41`）。`PM_MiniEquipManeger::getMiniEquipByType` /
  `getCanUseForRankEquip` 与 `cs_alphaEquip_down_equip_pos` 都用
  `GerTemplete::getGerStar == 8` 作为入口门槛：Type 142 只属于 8 星模板精灵，
  非 8 星的 Type 141 走普通 `0x2973`。
- `PM_AlphaGerManager::sc_alphaEquip_up_equip @0x12af214`（1600 bytes）固定读五个
  字段 `{u8 status, u64 gerUID, u8 pos, u64 itemUID, u8 mode}`，非零状态也全部读。
  `status == 0` 时按 mode 清理同 `(ger,pos)` 旧物品、设置目标物品的 `gerID/pos`
  （mode 1）或 `worlRankTeamGerID/worlRankTeamPos`（mode 2）并把精灵重新挂到编队；
  `status == 1/2/3/5` 用 `TK_Message::showMessage` 通用提示，`4` 对应文本
  `21200218`「该精灵或位置不允许穿戴该装备」，`6` 对应 `21200243`「槽位未开启」。
  服务端当前没有 AncientMyth 槽位解锁状态，也未建模 largefight 队伍装备，故
  `0x30..0x32` 按客户端默认首槽已开语义接受全部三槽，mode 2 明确返回 5 拒绝。

### 实现

- 无 schema 改动，复用既有 `role.equips` / `item_equip`（v52）。`World::
  OnAlphaEquipUpEquip` 校验顺序：请求可解析且 `mode` 为 1 或 2 → 精灵属于本角色
  → 物品存在且属于本角色 → 物品类型属于 125..130 / 139 / 142 → mode 2 回 5 →
  精灵模板 `FindAnyGer(type_id)->star == 8` → 槽位与类型匹配（125..130 精确映射
  `0x27..0x2c`，139 为 `0x30..0x32`，142 为 `0x36..0x41`）。
- 状态码：`0` 成功、`1` 非法请求/精灵、`2` 物品缺失、`3` 类型不支持、`4` 精灵或
  槽位不接受该物品、`5` mode 2 或保存失败回滚、`6` 槽位未开启（保留）。成功前
  快照 `role.equips` 与 `equips_dirty`，删除同 `(ger_uid,pos)` 原占用并删除该物品
  旧记录后写入新 `EquipRecord`，`SaveRole` 失败全量回滚。
- 应答固定回显 `{u8 status, u64 gerUID, u8 pos, u64 itemUID, u8 mode}`；
  `frame.hpp` `ResponseCommandFor` 显式登记 `0x4915 → 0x4916`，`world.cpp` dispatch
  接入 `kCmdAlphaEquipUpEquip`，`src/main.cpp` self-test 增加该映射断言。

### 验证

- `vertical_slice.py` 新增 1 条（共 **534 PASS**）：账号 `s33ae33` 领取 38010
  Alpha 精灵及 40001/40003/40007（Type 125/126/125）、23517（Type 139）、17101
  （Type 142）、41001（Type 131）；验证未知精灵 1、mode 0 1、缺失物品 2、芯片
  3、神装错槽/图腾错槽/迷你错槽/非 8 星模板精灵均 4、mode 2 5 且不改
  `item_equip`；成功装上 40001 槽 `0x27`、40003 槽 `0x28`、23517 槽 `0x30`
  再移到 `0x31`、17101 槽 `0x41`，40007 替换槽 `0x27` 并清掉 40001，`0x296D`
  `item_equips` 与 `0x4910` 均反映最终归属。
- `persistence_check.py` phase 117（3 条，共 **439 PASS**）：拒绝路径不写库、
  `item_equip` 测试物品行数为 0；成功落库 `item_equip` 四行（17101@0x41、
  23517@0x31、40003@0x28、40007@0x27）且老 40001 行删除、`0x4910` 回显；SIGKILL
  后 `0x296D`/`0x4910` 与 DB 四行保留、schema 保持 v73。
- `stub_report --no-log`：**337 implemented / 919 stubs**（较切片 32 减少 1 条）。

- 参见 `M7_PERSISTENCE.md`（无 schema 变更、phase 117）。

## 39. 切片 34：Alpha 神装芯片强化消耗（`cs_alphaEquip_diamond_reinforce_cost 0x4917 → 0x491a`）

### 反编译 / 配表取证

- `PM_AlphaGerManager::cs_alphaEquip_diamond_reinforce_cost @0x12ae278`（188 bytes，
  callers=1 `TK_SceneLoading::initDataOnFrame`，登录加载期主动拉取）写空参请求
  `{u8 0, u16 0x4917}`，并把应答命令设为 `0x491a`。
- `PM_AlphaGerManager::sc_alphaEquip_diamond_reinforce_cost @0x12af854`（392 bytes）
  解析固定结构 `{u32 materialItemID, u16 qualityCount, qualityCount × {u8 star,
  u16 levelCount, levelCount × {u8 level, u32 cost}}}`：首字段写入 `this+0x44`
  （`getItemTypeID`），质量分组数组存 `this+0x48`，每组 `star` 在 `+0x18`、
  等级数组在 `+0x20`，每条等级成本 `level` 在 `+0x18`、`cost` 在 `+0x1c`。
- `PM_AlphaGerManager::getAlphaEquipLevelCostNum @0x12b07d8` 用目标芯片
  `ItemData::getTemplateStar` 在 cost 数组中选组、用 `getItemLevel` 选等级并返回
  `+0x1c`；`PM_LayerAlphaEquipDiamondRefine::onResetWnd/onButtonClick1` 用它对比
  拥有的 `getItemTypeID()` 数量，前者写 `"%d/%d"` 并于 `onButtonClick1` 发
  `cs_alphaEquip_reinforce_diamond 0x491b`（材料不足仅提示）。
- `xml/item/diamond_quality`（TSV `id/title/star`）= `1 普通 2、2 稀有 3、
  3 罕见 4、4 传奇 5、5 神话 7`；真实强化 cost 阶梯由服务端下发且不在
  `decoded_xb` 中，`xml/item/diamond_choose` 只决定装备与芯片类型映射。

### 实现

- `Catalog` 解析 `xml/item/diamond_quality` 到 `AlphaDiamondQualityProto{id, star}`
  列表（按 `id` 排序），提供 `alpha_diamond_qualities()`、
  `alpha_diamond_quality_count()` 与 `AlphaDiamondReinforceCost(star, level)`；
  因真实服务端 cost 表不可得，使用确定性成本 `quality_id * 10 * level`。
- 新增 `World::OnAlphaEquipDiamondReinforceCost`：无参只读，输出
  `{u32 21225, u16 5, 5 × {u8 star, u16 9, 9 × {u8 level 1..9, u32 cost}}}`；
  不写库、无 schema 改动。`frame.hpp` `ResponseCommandFor` 显式登记
  `0x4917 → 0x491a`，`world.cpp` dispatch 接入 `kCmdAlphaEquipDiamondReinforceCost`。

### 验证

- `vertical_slice.py` 新增 1 条（共 **535 PASS**）：账号 `s34ae34` 连续两次请求
  返回相同 `(21225, 五档星组, 各 1..9 级成本)` 且 `0x4910` 背包保持空。
- `persistence_check.py` phase 118（2 条，共 **441 PASS**）：首次返回相同 cost
  阶梯且不创建 21225 物品行、schema v73；SIGKILL 后再次返回相同阶梯、无物品行且
  schema v73。
- `src/main.cpp` self-test 增加 `ResponseCommandFor(0x4917)==0x491A`、fixture
  `xml/item/diamond_quality` 五条解析与成本 helper 断言。
- `stub_report --no-log`：**338 implemented / 918 stubs**（较切片 33 减少 1 条）。

- 参见 `M7_PERSISTENCE.md`（无 schema 变更、phase 118）。

## 40. 切片 35：Alpha 神装芯片强化（`cs_alphaEquip_reinforce_diamond 0x491B → 0x491C`）

### 反编译 / 协议取证

- `PM_AlphaGerManager::cs_alphaEquip_reinforce_diamond @0x12ae334`（204 bytes）
  写 `{u8 0, u16 0x491b, u64 diamondItemUID}`，回调 `this+0x20 = 0x491c`；唯一
  caller `PM_LayerAlphaEquipDiamondRefine::onButtonClick1`：先用
  `getItemEntityCount(getItemTypeID())` 对比 `getAlphaEquipLevelCostNum(芯片 UID)`，
  材料不足只 `showMessage` 不发包。
- `PM_AlphaGerManager::sc_alphaEquip_reinforce_diamond @0x12af9dc`（680 bytes）
  先读 `{u8 status, u64 diamondUID}`；**仅 status==0** 再读
  `{u16 newLevel, u16 oldAttrCount, oldAttrCount×{u16 type, u64 value},
  u16 newAttrCount, newAttrCount×{u16 type, u64 value}}`。失败只消费 9 字节；
  成功把旧 `ItemData+0x80` 迁到 `oldAttrList`、清空后调 `ItemData::setItemLevel`
  并重建属性列表（`serverAlphaAttrToClientAttr` 映射）。`PM_LayerAlphaEquipDiamondRefine::onServerMsgRecv`
  在 `0x491c` 且首字节 0 时刷新窗口；`PM_LayerAlphaEquipDetail::onServerMsgRecv`
  对 `0x4916/0x491c` 首字节 0 刷新；`PM_AlphaGerManager/RegisterProto` 注册 `0x491c`。
- 成本沿用切片 34 的确定性阶梯：芯片模板 `star` 选 `quality_id`、`ItemLevel`
  选 cost 行（`quality_id*10*level`，1 级起、10 级封顶），材料固定 `21225`。

### 实现

- 新增 `World::OnAlphaEquipReinforceDiamond`：请求 `{u64 diamondUID}`，校验 uid/
  物品存在/Type 131..136/等级 `<10`，计算 `AlphaDiamondReinforceCost(proto->star,
  ItemLevel)`。
- 成功路径快照 `role.items`/`item_levels`/`item_levels_dirty`，扣 21225、
  `SetItemLevel(level+1)`、`SaveRole`；保存成功 pre-push `PushItemCounts(session,
  {21225}, true)`（栈空发 `0x297B`），失败全量回滚。状态：0 成功 / 1 非法或
  非芯片/未知品质 / 2 已满 10 级 / 3 材料不足 / 4 保存失败。
- 应答：失败仅 `{u8 status, u64 diamondUID}`；成功追加 `{u16 newLevel,
  u16 oldAttrCount+旧属性, u16 newAttrCount+新属性}`。两段属性列表当前都输出
  模板 `<Attribute>`（Type 131..136 芯片为空），服务端尚无独立芯片属性 roll 表。
- `frame.hpp::ResponseCommandFor` 显式登记 `0x491B → 0x491C`，`world.cpp`
  dispatch 接入 `kCmdAlphaEquipReinforceDiamond`；零 schema 改动，复用既有
  `item_level`、`item` 与 `item_alpha_diamond`。

### 验证

- `vertical_slice.py` 新增 1 条（共 **536 PASS**）：账号 `s35ae35` 验证未知 uid/
  非芯片回 1、无材料回 3（9 字节失败体），30 材料完成 level 1→3 并观察
  `0x2976`/`0x297b`，420 材料继续 4→10 与散尽、10 级再强化回 2 不扣料，
  二档芯片 41007 扣 20 升到 2，`0x4910` 等级与属性保持正确。
- `persistence_check.py` phase 119（3 条，共 **444 PASS**）：缺料拒绝后 100 材料
  1→5 落 `item_level`/`item` 行，SIGKILL 后 420 材料 5→10（余 70）、41007 扣 20
  （余 50）与 10 级封顶回 2 不扣料，再次 SIGKILL 保留 `item_level`/`item`/
  schema v73。
- `src/main.cpp` self-test 增加 `ResponseCommandFor(0x491B)==0x491C`。
- `stub_report --no-log`：**339 implemented / 917 stubs**（较切片 34 减少 1 条）。

## 41. 切片 36：Alpha 神装精炼阶位（`cs_alphaEquip_alphaRank 0x491E → 0x491F`、`cs_alphaEquip_alphaRankUp 0x4920 → 0x4921`）

### 反编译 / 协议取证

- `PM_AlphaGerManager::cs_alphaEquip_alphaRank @0x11ae400` 写
  `{u8 0, u16 0x491e, u64 itemUID}`，回调 `this+0x20 = 0x491f`；唯一 caller
  `PM_LayerAlphaEquipDetail::onResetWnd` 无条件发 `cs_alphaEquip_alphaRank`。
- `PM_AlphaGerManager::sc_alphaEquip_alphaRank @0x12afc84`（416 bytes）读
  `{u64 itemUID, u16 attrCount, attrCount×{u16 type, u64 value}, u32 materialID,
  u16 materialCount}`，填入 `ItemData+0x98`（与 `+0x90` 别名的阶位属性数组）与
  `item+0x18/+0x1c` 材料展示；`ItemData::ReadFromAlphaEquipSteam` 顺序为
  `+0x66` alphaRank、`+0x90` 属性、`+0x68` alphaSoulID、`+0xa0` 魂属性。
- `PM_AlphaGerManager::cs_alphaEquip_alphaRankUp @0x11ae4cc` 写
  `{u8 0, u16 0x4920, u64 itemUID, u16 selectedCount,
  selectedCount×{u32 itemID, u16 count}}`；`PM_LayerAlphaEquipAlphaRank::onButtonClick1`
  经 `canAlphaRankUpItemClick` / `addAlphaRankUpItem` / `deleteAlphaRankUpItem` 维护
  至多 4 个选材。`sc_alphaEquip_alphaRankUp @0x11afe24` 先读
  `{u8 status, u64 itemUID}`，仅 status==0 再读 `{u16 newRank,
  u16 attrCount, attrCount×{u16 type, u64 value}}`。
- 配表：`xml/alpha_ger_equip/alphaequip_rankrate` 20 行（`level 1..20` 成功率
  10000/10000/9900/…/100，`getAlphaRankRateByLevel @0x11b4638` 按
  `current_rank+1` 查行，无行即满阶）；`xml/alpha_ger_equip/scroll_rate`
  10 行（`41050..41059 → 100..2000`，`getAlphaRankRateByItemID @0x11b46b0`）；
  材料固定 `32185` 百炼石，`alphaRankUp` 成本 `10*(rank+1)`（到满阶为 0）。
  阶位属性无独立 roll 表，按模板 `<Attribute>` 做确定性
  `floor(value * rank / 10)`（rank 0 为空），`WriteAlphaEquipData` 据此输出
  `alpha_rank`（仅 Type 125..130）与 `alpha_rank_attrs`，`alphaSoulID` 仍 0。

### 实现

- 新增 `Catalog::AlphaRankRateForLevel` / `AlphaScrollRateForItem` /
  `AlphaRankUpCost` / `alpha_rank_max_level`，解析上述两张配表（跳过 level/id 0
  与 success 0）。
- schema **v74** 新增幂等 `item_alpha_rank(role_id, item_id, alpha_rank)`，
  PK `(role_id,item_id)`；`Role::ItemAlphaRank/SetItemAlphaRank` 配合
  `item_alpha_ranks_dirty`，`SaveItemAlphaRanks`/`LoadItemAlphaRanks` 并入
  `SaveRole`/载入流程，`ConsumeItem` 归零同步删行。
- `World::OnAlphaEquipAlphaRank`：校验 uid/物品/Type 125..130/归属，应答
  `{u64 itemUID, u16 nextAttrCount+attrs, u32 materialID, u16 cost}`；满阶时
  下一阶属性/成本为 0。
- `World::OnAlphaEquipAlphaRankUp`：校验选材（最多 4 卷轴、数量合法、卷轴类型
  与累计成功率 `<=9999`），材料不足回 4；快照 `items`/`item_alpha_ranks` 后扣
  `32185` 成本与选材卷轴，按 `CombineNextSeed(role, serial) % 10000` 与
  `serial=(rank<<32)^(item_id<<16)^base_before` 判定升级；成功写
  `SetItemAlphaRank(rank+1)` 并 `SaveRole`，失败回滚。状态：1 成功 /
  2 roll 失败（已扣料）/ 3 非法请求或选材 / 4 缺材料 / 5 保存失败；成功
  `PushItemCounts(pre_push=true)` 后追加 `{u16 newRank, u16 attrCount+attrs}`。
- `frame.hpp` 登记 `0x491E→0x491F`、`0x4920→0x4921`，`world.cpp` dispatch 接入；
  `WriteAlphaEquipData` 输出真实阶位与派生属性。

### 验证

- `src/main.cpp` self-test 增加 `ResponseCommandFor(0x491E)==0x491F` /
  `(0x4920)==0x4921`，fixture 加 `alphaequip_rankrate` / `scroll_rate` 并断言
  成功率/卷轴倍率/成本阶梯/满阶上限。
- `vertical_slice.py` 新增 1 条（共 **537 PASS**）：查询/非法查询/缺料 4/
  非法选材 5 例/rank 0→1→2/roll 失败扣 30 料保 rank/升 3/带卷轴 41050 成功率
  9900+100 升 4 扣 40+1 卷/4 卷不足回 4/盾升 1/最终 `0x4910` 校验
  `alpha_rank` 与 `alpha_rank_attrs`。
- `persistence_check.py` 新增 phase 120（4 条，共 **448 PASS**）：缺料/溢出拒绝、
  升 0→2 落 `item_alpha_rank` 与 `item` 行、SIGKILL 保留、roll 失败消耗 30 保
  rank 后升 3、选卷轴提升到 9900 升 4 并耗 1 卷、v73 删表回拨迁移重建空表且
  保留物品、持久化 rank20 的满阶查询/0x4910 双倍模板属性与 rankUp 拒绝。
- schema **v74**、`stub_report --no-log`：**341 implemented / 915 stubs**。

## 42. 切片 37：Alpha 神装卸下（`cs_alphaEquip_down_equip_pos 0x4922 → 0x4923`）

### 反编译 / 协议取证

- `PM_AlphaGerManager::cs_alphaEquip_down_equip_pos @0x12ae678` 构造
  `{u8 0, u16 0x4922, u64 gerUID, u8 pos, u8 mode}`，应答 `this+0x20 = 0x4923`；
  发包前校验 `TK_GerManager::getGerDataByUID` 存在、
  `getGerTempleteByID(getGerTypeID).getGerStar()==8`。三个 caller
  （`PM_NodeAncientMythDetail::onDownEquip`、`ItemManager::cs_item_down_equip`、
  `PM_AlphaGerManager::cs_alphaEquip_down_equip`）均传 `mode=1`；`cs_item_down_equip`
  在返回 0 时回退到 `0x2971 cs_item_down_equip`。
- `PM_AlphaGerManager::sc_alphaEquip_down_equip @0x12b0088`（564 bytes）先读
  `{u8 status}`，**仅 status==0** 再读 `{u64 gerID, u64 itemUID, u8 pos,
  u8 mode}`；随后校验 `getItemGerID()==gerID`、`getItemPos()==pos` 且 gerID!=0，
  在 `TK_TeamData` 8 槽中按 GerID 找到槽位并 `equipDownByItemUID`，清空
  `ItemData::gerID/pos` 并 `sendTheDataToArray`。`mode 2` 在客户端走独立的
  `PM_WorldRankMatchManager` largefight 状态，未建模。

### 实现

- 新增 `World::OnAlphaEquipDownEquip`：解析 `{u64 gerUID,u8 pos,u8 mode}`，
  校验本人 Ger、模板存在且 8 星、`mode==1`；在 `role.equips` 查找匹配
  `(gerID,pos)` 且在背包存在的装备记录，快照 `equips/equips_dirty` 后删除并
  `SaveRole`，失败回滚。状态：0 成功 / 1 非法请求或精灵非本人/非 8 星 /
  2 该槽位无装备 / 3 mode 非 1 或保存失败。
- 应答与客户端条件读取一致：失败只写 `{u8 status}`；成功写
  `{u8 status, u64 gerUID, u64 itemUID, u8 pos, u8 mode}`。
- `frame.hpp` 显式登记 `0x4922→0x4923`，`world.cpp` dispatch 接入；不新增
  schema，复用既有 `role.equips`/`item_equip`。

### 验证

- `src/main.cpp` self-test 增加 `ResponseCommandFor(0x4922)==0x4923`。
- `vertical_slice.py` 新增 1 条（共 **538 PASS**）：账号 `ae37` 验证未知精灵、
  非 8 星初始精灵、mode 0、空槽拒绝不改 `item_equip`；上装剑/盾/图腾/迷你后逐项
  卸下并回显 ger/item/pos/mode，重复卸下回 2，mode 2 回 3 不改状态，
  `0x4910` 显示对应物品 `ger_id=0/pos=0`。
- `persistence_check.py` 新增 phase 121（5 条，共 **453 PASS**）：拒绝路径不写库，
  四件神装落 `item_equip`，卸剑后 DB 只删剑行且 SIGKILL 保留，mode 2 不改状态，
  再卸盾/图腾/迷你后 `item_equip` 仅余基线行、五件物品仍在 `item` 表、
  schema 保持 v74。
- `stub_report --no-log`：**342 implemented / 914 stubs**。

## 43. 切片 38：Alpha 神装洗灵（`cs_alphaEquip_spirit 0x4925 → 0x4926`）

### 反编译 / 协议取证

- `PM_AlphaGerManager::cs_alphaEquip_spirit @0x12ae8f8`（232 bytes）构造
  `{u8 0, u16 0x4925, u64 gerUID, u16 itemID}`，应答回调号为 `0x4926`；唯一
  caller `PM_LayerMainAlphaEquipSoul::onSendProto @0x17c22e4`，从 `this+0x300`
  取消耗材料 UID、`this+0x2f0` 取 gerUID，并以材料 `ItemData::getItemID()` 作为
  `itemID`。
- `PM_AlphaGerManager::sc_alphaEquip_spirit @0x12b02bc`（472 bytes）先读
  `{u8 status}`，**仅 status==1** 再读 `{u64 itemUID, u16 alphaSoulID, u16 attrCount,
  attrCount×{u16 type, u64 value}}`；随后用 `ItemManager::getItemDataByUID` 找到
  神装并调用 `ItemData::setAlphaSoulID`（写入 `ItemData+0xd`/`+0x68` 精魄域）、
  `CCArray::addObject` 重建 `+0xa0` 属性表。
- `alphaequip_soul_information` 实测 30 数据行（1..30），仅以 `des1` 文本描述
  精魄，无数值列；属性类型按 `type` 分组确定性推导：`type` 1..3 → 113 神暴击率，
  4..6 → 107 神攻击%，7..8 → 108 神生命%，值均为 `quality*300+300`
  （品质 1/2/3 对应 600/900/1200）；`type` 9 → 115 神控制命中，10 → 116 神控制
  闪避，值为 `quality*3+3`（6/9/12，非小数属性）。`PM_DataHelper::
  serverAlphaAttrToClientAttr @0x1352238` 是 101..117 → 0..16 的恒等映射表；
  `ItemManager::isAttrValueDecimal` 将 107..114 视为小数值属性。
- 精魄材料 42001..42012：`offset = material_id-42001`，`quality = offset/4+1`
  （3 档品质 × 4 个家族），`group = offset%4` 依次映射候选组 1..3（自然）、
  4..6（强攻）、7..8（守护）、9..10（灵魂）；`AlphaSoulForMaterial(material, roll)
  = candidates[roll % size]`。洗灵 roll 沿用切片 36 的确定性种子：
  `serial = (old_soul<<32) ^ (item_id<<16) ^ material_before`，
  `roll = CombineNextSeed(role, serial) % 10000`。

### 实现

- `catalog.hpp/cpp` 新增 `AlphaSoulProto{id,type,quality,attr_type,attr_value}`、
  `kAlphaSoulMaterialMin=42001`/`kAlphaSoulMaterialMax=42012`/
  `kAlphaSoulMaterialPerQuality=4`，解析
  `xml/alpha_ger_equip/alphaequip_soul_information`（校验 `type` 1..10、`quality`
  1..3）并建立 `alpha_soul_index_`，提供 `alpha_soul_count()`、`alpha_souls()`、
  `FindAlphaSoul(id)`、`AlphaSoulCandidatesForMaterial(material_id)`、
  `AlphaSoulForMaterial(material_id, roll)`、`AlphaSoulAttrs(soul_id)`。
- `domain.hpp/cpp` 新增 `Role::item_alpha_souls`（`map<item_id, soul_id>`）与
  `item_alpha_souls_dirty`、`ItemAlphaSoul`/`SetItemAlphaSoul`（soul 0 删行标脏），
  `ConsumeItem` 删除物品时同步清理。
- `repository.hpp/cpp` schema 升至 **v75**，v74→v75 幂等新增
  `item_alpha_soul(role_id INTEGER NOT NULL, item_id INTEGER NOT NULL,
  alpha_soul_id INTEGER NOT NULL, PRIMARY KEY(role_id,item_id))`；
  `SaveItemAlphaSouls`/`LoadItemAlphaSouls` 全表 DELETE+INSERT 并清理非法/无主
  行，接入 `SaveRole`/`LoadRole` 聚合。
- `world.hpp/cpp` 新增 `kCmdAlphaEquipSpirit=0x4925`、
  `kScAlphaEquipSpirit=0x4926` 与状态 1 成功 / 2 非法请求 / 3 无材料栈 /
  4 保存失败；`OnAlphaEquipSpirit` 校验本人神装（Type 125..130）、材料 id
  42001..42012、材料存在且 Type 140、候选非空，按上述规则 roll 精魄并消耗 1 个
  材料，修改前快照 `items/item_alpha_souls/dirty`，`SaveRole` 失败全量回滚；
  成功 `PushItemCounts(session, {material_id}, pre_push=true)` 并回
  `{u8 1, u64 itemUID, u16 alphaSoulID, u16 attrCount, attrCount×{u16 type,
  u64 value}}`，失败仅回 `{u8 status}`。`WriteAlphaEquipData` 输出真实
  `0x68 alphaSoulID` 与 `0xa0` 属性行，并将精魄限制在 Type 125..130。
- `frame.hpp` 显式登记 `0x4925→0x4926`，`world.cpp` dispatch 接入；不触碰
  generated stub。

### 验证

- `src/main.cpp` self-test 增加 `ResponseCommandFor(0x4925)==0x4926`，并覆盖
  30 条 fixture 的精魄解析、各类型属性推导、候选映射与 `AlphaSoulAttrs`。
- `vertical_slice.py` 新增 1 条（共 **539 PASS**）：账号 `ae38` 验证未知物品、
  材料当装备、芯片、材料 id 越界、材料类型非 140、缺栈六条拒绝路径且背包不变；
  使用 42001×4、42002×6、42003/42004/42005/42012 各 1 连续洗灵，校验回包属性、
  `0x2976/0x297b` 推送及最终 `0x4910` 剑/盾精魄与属性、芯片无精魄。
- `persistence_check.py` 新增 phase 122（6 条，共 **459 PASS**）：拒绝路径不写
  `item_alpha_soul` 且材料保留；42001/42002 消耗并写入
  `item_alpha_soul`、`0x4910` 回显、schema v75；SIGKILL 后保留；reload 后
  用 42004 覆盖剑精魄并消费材料；再次 SIGKILL 保留；删除 `item_alpha_soul`
  并回拨 `user_version=74` 后启动自动迁移到 v75、表为空、`item` 行不变且
  `0x4910` 无精魄。
- `stub_report --no-log`：**343 implemented / 913 stubs**。

## 44. 遗留 / 待办

- 其余装备/物品后端命令（如 `cs_item_compound 0x2987`、`cs_item_use_info 0x298D`、
  `cs_largefight_item_equip 0x465A` 等）仍为 STUB；
- 其它装备后端命令仍待按证据逐条实现；
- 普通装备槽位（类型 1 列表）在客户端上仅走换装/选择流程，未提供独立卸下按钮，
  卸下原 UI 入口以阵型宝石面板验证；
- 训练师装备槽（gerID=1000，pos `0x6f..`）协议校验已支持，但原训练师 UI 未逐项点验；
- B8 剩余 913 条协议桩只登记、不批量实施。
