# HANDOFF —— 唯一入口

> 每次开工先读本文；历史细节按需查对应模块规格、`ARM64_CHECKLIST.md`、`M7_PERSISTENCE.md`
> 或 `git log`。
> 2026-12-22 文档整理：旧的 `HANDOFF_NEXT.md` / `HANDOFF_PROMPT.md` / `HANDOFF_M5.md` /
> `HANDOFF_M6.md` / `HANDOFF_ARCHIVE_2026-10.md` / `BASELINE.md` 已合并或删除，
> 原文件可在 git 历史中取回；`NEXT_STEP.md` 收敛为索引占位。

---

## 1. 一句话现状

`pkq-server`：《去吧皮卡丘 / 热血精灵王》v9.7.1 的 C++20 单机服务端（协议 framing、
SQLite 持久化、arm64 真机联调）。**B 档路线已完成，B7 可验项全部验收，不可达项已留证**。
当前 schema **v84**，构建/自测/ctest 全绿：

- `vertical_slice.py`：**572 PASS**（M54 A3 切片 16 双打联赛 `0x502A/0x52D3/0x52D8/0x52DB/0x52DD/0x52DF/0x52E1/0x52E3/0x52E7/0x52E9` + 推送 `0x52EC` 新增 6 步：solo 队伍/初始周期/阵容排序与非法拒绝；五次 sign 全胜并推 `0x52EC` 4 角色行 + 4 战斗机、分数 150/段位 1-1、次数耗尽 status 5；rankinfo 各类型；record_list 分页/最新在前与 replay；cancel + times_buy 10000/15000 与金币不足；补金币后 13 次购买到 max 20/next 85000/上限 status 3；此前 M54 A3 切片 15 精灵特训 `0x5BCD/0x5BCF/0x5BD1/0x5BD3/0x5BD5` 新增 1 条 7 步：`info` 回 7 营地/46 教官池/20 钻取回与 50 钻刷新成本、畸形包回空、未达标精灵拒绝；`refresh` 扣 50 钻只重摇请求营地并共享定时器、非法 room/ger 回 status 0；`study` 消耗 20323、预推 `0x5BCE` + `0x2976`；前置门槛 31 学满 10 次回 status 5 不扣料、11 号营地升 1 级后解锁；`retrieve` 40 钻取回 2 层 buff 且超额回 0；`fight` 确定性胜利回 structDatas + 1×20323、击杀后教官隐藏且重放/过期 token/不合格拒绝；再次付费刷新恢复 11 号营地阵容而 buff 保留、钻石轨迹收在 860）；此前 M54 A2 切片 14 精灵皮肤 `0x28BC/0x28F6/0x28D1` 新增 1 条 3 步：列表按 37010/47010/38090 与暗金 remap 过滤、畸形/未知/未拥有/跨类型选择拒绝；Type-19 物品 1051/1052/1381 单次使用消耗并推 `0x28D1`、重复使用不扣；选择 1051/1052、默认 0、暗金 47010 选 1051、38090 选 1381 并回显 `skin_id`；此前 M54 A2 切片 13 队伍标签/图标 `0x28C0..0x28CF` 新增 1 条 5 步：畸形/未解锁/钻石不足不改状态；买 tag 扣 100 钻并推 `0x277F/0x277D`、图标表覆盖与重复拒绝；`set_tag` 存整份快照后 `saved_tag` 回放主/副官/道具/奖章与阵型、坏道具不破坏 tag0；`change_tag` 换上阵与装备并回显、切回恢复、锁定/尾随拒绝；买满 10 槽归零再买回 2；此前 M54 A2 切片 12 精灵养成 `cs_petRaise_* 0x571D..0x5747` 新增 1 条：新号 `pr40` 依次走 info/get_pet/free/feed/upgrade_info/upgrade/all_pet/my_pet/pet_master/rank/adventure/unlock/end_reward 与 replace，校验各应答字段/错误状态/背包消耗/场景与排名面板；此前 M54 A2 切片 11 协调训练师 `cs_balancetrainer_info/levelup 0x54D8/0x54DA → 0x54D9/0x54DB` 新增 1 条：info 57 模板 × 5 部位、7130 table_id1 pos2..6 映射 38..42，畸形/未知目标/缺失部位/非阶 cap 空请求/未知 uid/品质 7 材料/重复 uid 全部拒绝且不消费；此前切片 10 饲育 `cs_trainerRear_brief/info/insert/mature/accelerate 0x41A1/0x41A3/0x41A6/0x41A8/0x41AA → 0x41A2/0x41A4/0x41A7/0x41A9/0x41AB` 新增 1 条：新角色无饲育席时 brief/info 空且 insert/mature/accelerate 拒绝且不消费，B3 段落改为真实空清单；此前切片 8 闪光分支升阶 `cs_pinkger_branch_up_rank 0x35FD → 0x35FE` 新增 1 条：非闪光目标/未知 uid/非法分支/65 食物/截断/空包 9 条拒绝均回 `{u8 status=2}`；此前切片 7 灵源装备额外属性 `cs_soulEquip_extra_z_attr 0x60ED → 0x60EE` 新增 1 条：合法目标/训练师 1000/src2/未知目标/非法 src/空包/截断共 7 条校验 `{src,targetID,count,rows}` 回显与空行列表；此前 M54 A2 切片 6 水晶链 cs_crystal_info/uplevel/uprank `0x533A/0x5335/0x5337 → 0x533B/0x5336/0x5338` 新增 1 条：18 条对锁定初始精灵、未知 uid、零值/截断/空包请求均回 `{u8 status=2}` 无尾随字节；此前 M54 A2 切片 5 小百变怪换体 `cs_ger2_exchange 0x47E7 → 0x47E8` 新增 1 条：拒绝未知 uid/非 37350 源/目标 0/超 0xFFFF/非 supergeneral/闪光形态/小百变怪目标/截断/空包八条均回 `{u8 status=2}` 无尾随字节；此前 M54 A2 切片 4 闪光升阶 `cs_pinkger_up_rank 0x35E9 → 0x35EA` 新增 1 条：6 条非法/畸形请求（非闪光/未知目标/重复自身食物/超过 64/缺包/空包）均回 `{u8 status=2}` 无尾随字节且不扣金币；此前 M54 A2 切片 3 M18 精灵批量升星 `cs_ger_batch_uprank 0x28FA → 0x28FB` 新增 1 条：空列表/未知目标/自身当材料/截断包四类请求均回 `{u8 status=2}` 无尾随字节；此前 M54 A2 切片 2 M18 精灵二转换体 `cs_ger_second_transmigration 0x28FC → 0x28FD` 新增 1 条：拒绝品质 5/未知 uid/空包/截断包四类请求均回 `{u8 status=2}` 无尾随字节；此前 M54 A2 切片 1 M18 精灵二转升星 `cs_ger_second_up_rank 0x28F8 → 0x28F9` 新增 1 条：拒绝品质<20/未知 uid/自身当材料/截断包四类请求均回 `{u8 status=2}` 无尾随字节；此前 M41 切片 38 Alpha 神装洗灵 `cs_alphaEquip_spirit 0x4925 → 0x4926` 新增 1 条：错误 uid/材料当装备/芯片/材料越界/非 140/缺栈六条拒绝不改背包；42001×4、42002×6、42003/42004/42005/42012 各 1 连续洗灵，校验确定性属性回包、`0x2976/0x297b` 推送与最终 `0x4910` 剑/盾精魄与属性、芯片无精魄；此前切片 37 Alpha 神装卸下 `cs_alphaEquip_down_equip_pos 0x4922 → 0x4923` 新增 1 条：拒绝未知/非 8 星精灵、mode 0/2 与空槽，卸下剑/盾/图腾/迷你回显 `{gerUID,itemUID,pos,mode}`、重复卸下回 2，失败仅回 status 字节且 `0x4910` 显示 `ger_id=0/pos=0`；此前切片 36 Alpha 神装精炼阶位 `cs_alphaEquip_alphaRank 0x491E → 0x491F` / `cs_alphaEquip_alphaRankUp 0x4920 → 0x4921` 新增 1 条：查询下一阶属性/32185 成本、缺料/非法选材、roll 失败扣料保 rank、卷轴 41050 将 99% 升到 4、满阶拒绝与 `0x4910` 派生属性；此前切片 35 Alpha 神装芯片强化 `cs_alphaEquip_reinforce_diamond 0x491B → 0x491C` 新增 1 条：失败仅回 `{u8 status,u64 diamondUID}`（未知 uid/非芯片回 1、缺材料回 3），材料 30 完成 1→3 并以 `0x2976/0x297b` 推送、420 材料升至 10 级与封顶回 2 不扣料、二档芯片 41007 扣 20 升 2，`0x4910` 等级/属性保持；此前切片 34 Alpha 神装芯片强化消耗 `cs_alphaEquip_diamond_reinforce_cost 0x4917 → 0x491a` 新增 1 条：无参返回材料 21225、五档 `diamond_quality` 星级 2/3/4/5/7 的 1..9 级确定性 `quality_id*10*level` 消耗、重复稳定且背包不变；此前切片 33 Alpha 神装上装 `cs_alphaEquip_up_equip 0x4915 → 0x4916` 新增 1 条：拒绝未知精灵/物品/Type 131/错槽/非 8 星模板精灵/mode 2、神装 0x27/0x28、AncientMyth 图腾 0x30→0x31、EX 迷你 0x41、替换槽 0x27 与 `0x296D`/`0x4910` 归属；此前切片 32 Alpha 神装镶嵌芯片 `cs_alphaEquip_inlay_diamond 0x4913 → 0x4914` 新增 1 条：拒绝非法装备/槽位/类型、镶嵌/替换/移槽回显旧芯片与旧装备、`0x4910` 芯片行与装备 ger/pos 继承；此前切片 31 Alpha 神装背包列表 `cs_alphaEquip_bagList 0x490D` 532 PASS、切片 30 Alpha 精灵巨化经验 `cs_alphaGer_up_enormous_exp 0x48C7` 531 PASS、Alpha 精灵 bagList/attr/up_fight/down_fight 528 PASS、阵型装备洗炼 524 PASS、Z 纯晶升阶/精炼 518 PASS、日常奖励面板 510 PASS、专属装备标记/升级 508 PASS、飞机装备加载 505 PASS、技能宝石批量合成 504 PASS、装备兑换 496 PASS、一键换装 493 PASS、装备退化 490 PASS、宝物精炼 487 PASS、符石吞噬 482 PASS、粉色装备升品 477 PASS、符文传奇锻造 474 PASS、符文精炼升品 471 PASS、神赐锻造 468 PASS、传奇锻造进阶 466 PASS、完美精炼 464 PASS、传奇锻造 462 PASS、装备升品 460 PASS、粉色装备升星 459 PASS）
- `persistence_check.py`：**535 PASS**（M54 A3 切片 16 双打联赛 phase 137 三条：schema v84 新增幂等 `role_double_battle_state`/`role_double_battle_lineup`/`role_double_battle_record` 三表，新号 2v2 两场 sign 后直查三表与 `PRAGMA user_version=84`（score=60、can/max=3/5、next=10000、rank 1-0、record_seq=2、lineup 两行、两条 record 含 players_blob/fight_blob）；SIGKILL 重载保留分数/次数/阵容/战报且 replay 可用，times_buy 扣 10000 金币并升 can/max/next 为 4/6/15000；回拨 v83 删三表启动迁移重建空表并重置周期/战报；此前 M54 A3 切片 15 精灵特训 phase 136 五步：schema v83 新增幂等 `role_special_training_state`/`role_special_training_camp`/`role_special_training_master`/`role_special_training_buff` 四表，刷新/两次学习/取回/战斗后直查四表与 `PRAGMA user_version=83`（7 营地、42 教官、11 号营地 slot 行、buff 行、20323=4、1930 钻）；SIGKILL 重载恢复定时器/阵容/buff/背包且已击败教官仍拒绝；SQL 置 42 号营地满熟练后 `0x5BCE` 切单终极教官 10007/3 奖励/10 级、击杀写 `ultimate_available=0` 并发 3×20323 落库 buff；第二次 SIGKILL 保留终极教官已击败状态；回拨 v82 删四表启动迁移重建空表且新阵容/背包/uid 保留）；此前 M54 A2 切片 14 精灵皮肤 phase 135 三条：schema v82 在 `ger` 增 `skin_id` 并建幂等 `role_ger_skin`，三次 `cs_item_use` 解锁 1051/1052/1381、推 `0x28D1` 并消耗物品，`cs_ger_skin_list` 状态与 37010=1051/47010=1051/38090=1381 选择直查 `role_ger_skin`/`ger.skin_id`/空 `item` 表与 `PRAGMA user_version=82`，SIGKILL 重载后选择 0→1052 并再 SIGKILL 保留，回拨 v81 删表、`DROP COLUMN skin_id` 启动迁移重建表/列并把三组皮肤归 0；此前 M54 A2 切片 13 队伍标签/图标 phase 134 三条：schema v81 建幂等 `role_team_tag_state`/`role_team_tag`/`role_team_tag_member`/`role_team_tag_entry`，新号买 tag 扣 100 钻、set_icon、set_tag 快照（主 2 副官 1、道具/奖章条目、formation_type）直查四表与 `PRAGMA user_version=81`，SIGKILL 重载后 `saved_tag`/`change_tag` 回放一致、再 SIGKILL 保留，回拨 v80 删四表迁移重建空表并重置；此前 M54 A2 切片 12 精灵养成 phase 133 三条：schema v80 建幂等 `role_pet_raise`/`role_pet_raise_scene`/`role_pet_raise_pet`，空手领 uid1 + 32132 蛋领 uid2 + 喂养 2 次 32129（satiety 50/feed_count 2/level 5/growth 1000）+ `replace` uid2 并在场景 1 冒险，DB 三表逐字段核对后 SIGKILL 重载场景/两宠/喂养/冒险一致，SQL 置 evolved_count=4 后 `0x5745` 解锁场景 2 幂等并再 SIGKILL 保留，回拨 v79 删三表迁移重建空表且 info 归零；此前 M54 A2 切片 11 协调训练师 phase 132 七条：schema v79 建 `role_balance_trainer`，拒绝 importance71/level2/quality7/非 cap 空请求，9 只品质 0 7★ importance70 精灵→level1 exp10 落行并 `0x28BE` 删 9 行，SIGKILL 保留，61 只→level5 exp0 且 RewardInfo 显示 33110，空材料突破扣 33110→level6 exp0，SIGKILL 保留且重放旧 uid/非 cap 突破拒绝，回拨 v78 删表迁移重建空表回 level0；此前切片 10 饲育 `cs_trainerRear_brief/info/insert/mature/accelerate 0x41A1/0x41A3/0x41A6/0x41A8/0x41AA → 0x41A2/0x41A4/0x41A7/0x41A9/0x41AB` phase 131 十一条：schema v78 建 `role_brood`、职业 2 开 3 空席且 brief/info 空；产蛋 2010+2010 消耗双亲并写 14400 秒行且 `0x28BE` 双删；6 类非法请求与未完成 mature 拒绝不保存、加速 10 分钟扣 50 钻且 240 分钟封顶、brief 翻 ready；成熟发 31001..31003 蛋并 `0x2975` 推送清席；孵蛋 31021 消耗 1 写 50400 秒行、3 类非法拒绝；加速孵化 10 分钟扣 50 钻及超额拒；SIGKILL 保留空产蛋席/占用孵化席/8700 钻/背包/表行；再加速 840 分钟（4200 钻→4500）成熟产出资质 0 星 7 精灵并 `0x28EA` 落库、清 `role_brood`；再次 SIGKILL 保留且重放 mature/insert 拒绝不产新奖励；回拨 v77 删表迁移重建空表且保留精灵/蛋/4500 钻；此前切片 8 闪光分支升阶 `0x35FD → 0x35FE` phase 130 六条：非树/错量/重复/自身/错型/超 601 级食物及畸形包拒绝不改状态；37230 q6→37250 q7 新 uid 保留等级/经验、扣 40,000,000 金币+3200×32106+两本体、主阵槽与晶体迁移并清旧装备、预推 `0x28EA`/`0x28AC`/`0x2984`；SIGKILL 保留与重放拒绝；自分支 37230 q6→37230 q7 再新 uid；金币不足 20,000,000 拒绝不扣；再次 SIGKILL 保留两结果；schema 仍 v77；此前切片 7 灵源装备额外属性 `cs_soulEquip_extra_z_attr 0x60ED → 0x60EE` phase 129 四条：schema v77 建幂等 `item_soul_attr` 且 Type 115..118 背包/装备记录输出六槽词条；111/112 装备词条按服务端属性求和（2=325/3=600/63=50/64=30）且排除背包/121 槽，未知/非法/畸形请求无推送无 DB 改；SIGKILL 保留聚合/词条表 v77；回拨 v76 删表迁移重建空表且物品/装备保留；此前 M54 A2 切片 6 水晶链 `cs_crystal_info/uplevel/uprank 0x533A/0x5335/0x5337 → 0x533B/0x5336/0x5338` phase 128 六条：解锁前缀按 star/awake/role-level 与物理/非物理第 5 槽 type 6/12 回 11 槽及默认状态、锁定精灵仅 1 槽；非活跃/未解锁槽、零值/超预算、缺金/缺料/未知 uid 均拒绝且不改状态/推送；type 2 花 5000 金币得 level exp 5000 与 rank exp 50 分别落库；type 1 升到 level 2/exp 10000 后花 100+300+30500 晶簇 32024 到 rank 7 保留 level exp；SIGKILL 后 level/rank 部分经验与 rank 7 保留、满阶与超额重放拒绝且金币/道具不变；此前 M54 A2 切片 5 小百变怪换体 `cs_ger2_exchange 0x47E7 → 0x47E8` phase 127 四条：12 类非法源/目标/主阵/家园/环绕物与 3 类畸形包拒绝且不扣金不写库；`37350`→`37010` 原地换型保留星/级/经验并推 `0x28EA` 刷新帧，`37230` q6→分支低阶拒绝、`37230` q6→`37230` 基础目标通过、`37250` q7 分支目标通过（源品质逐只递增）；SIGKILL 后换型后类型/源行/金币保留且重放旧源均回 2；此前 M54 A2 切片 4 闪光升阶 `cs_pinkger_up_rank 0x35E9 → 0x35EA` phase 126 六条：拒绝非闪光/错型/自身/重复/601 级/缺材料与四类畸形包且不扣不删；37010 q3→q4 扣 25000000 金币 + 1800×32106 + 一只 37010 本体并落 v75；SIGKILL 后q4/5000000 金币/删体与 200×32106 保留且缺金缺料重放拒绝；32106 仅 100 时 q4 拒绝不扣不删；分支树 37230 q6→q7 接受 37230 q2 + 37250 q5 两本体并扣 40000000 金币 + 3200×32106；最终 SIGKILL 保留 q4/q7、20000000 金币与 1800×32106，重放删料回 2；此前 M54 A2 切片 3 M18 批量升星 phase 125 六条：13 类非法目标/材料/数量与 4 类空/截断请求均拒绝且不扣不删；5010 q5→q8 扣 611248 金币+600 星之砂并删 3 只材料落 v75；缺金币 7010 q6→8 与缺砂 A q8→9 拒绝；SIGKILL 保留；补足后 7010 q6→q8 余 700 砂、闪光目标 27010 q5→q6 扣 700 砂至 4718767 金币；再次 SIGKILL 保留且重放删料回 2；此前 M54 A2 切片 2 M18 二转换体 phase 124 四条：拒绝 q23/q29 缺料/super 形态/star5 q24/未知/空/截断请求均不扣料不推送；7010 q24→25 经 `rankgod1=30007` 消耗 20046×400/20047×200/20048×20/20049×50 并推 `0x297b` 删栈且金币不变；20711 q29→30 经 `ranksaint1=40008` 消耗 1200/600/60/150 余 20047×10 并推 `0x2976`+`0x297b`；SIGKILL 后双星/余料/删栈/schema v75 保留且重放两目标均回 2；此前 M54 A2 切片 1 M18 二转升星 phase 123 五条：2000 万金币不足时 7010 q20 请求拒绝不改状态；13 条非法目标（未知/低质/q24/spconst0）/材料（品质5/闪光/错星/重复/自身/缺失）/数量（空/少/多）拒绝且不删行不扣金；7010 q20→21 选 7003 扣 3000 万与两只 7011 材料并推货币+`0x28be` 落库；20701 q25→26 选 7001 扣 4800 万与四只材料；SIGKILL 后双星/1.22 亿金币/删行保留且空料重放仍拒绝，schema 仍 v75；此前 M41 切片 38 phase 122 spirit 6 条：拒绝路径不写 `item_alpha_soul` 且材料保留、42001/42002 消耗写入精魄并由 `0x4910` 回显且 schema v75、SIGKILL 后保留、reload 后用 42004 覆盖剑精魄、再次 SIGKILL 保留、删除表并回拨 v74 后启动迁移重建空表且 `item` 行不变；此前切片 37 phase 121 down_equip_pos 5 条：拒绝路径不写 `item_equip`、上装四件落库与 `0x4910` 回显、卸剑后 SIGKILL 保留且 DB 仅删剑行、mode 2 回 3 不改状态、卸完仅余基线行且五件物品仍在 `item`、schema v74；此前切片 36 phase 120 alphaRank/alphaRankUp 4 条：缺料/溢出拒绝、0→2 落 `item_alpha_rank` 与 `item` 行、SIGKILL 后 roll 失败扣料保 rank 并升 3、卷轴 41050 升至 4（rate 9900）且耗 1 卷、v73 删表回拨迁移重建空表且物品保留、持久化 rank20 满阶查询/0x4910 双倍属性/rankUp 拒绝，schema v74；此前 phase 119 Alpha 神装芯片强化 `cs_alphaEquip_reinforce_diamond 0x491B` / `0x491C` 3 条：缺料回 3 后 100 材料 1→5 落 `item_level` 与 `item` 行、SIGKILL 后 420 材料 5→10（余 70）、41007 扣 20 升 2（余 50）与 10 级封顶回 2、再 SIGKILL 保留满级/二档/50 材料与 schema v73；此前 phase 118 现 2 条含无 schema 改动的 Alpha 神装 `cs_alphaEquip_diamond_reinforce_cost 0x4917` / `0x491a` 返回 21225 与五档 1..9 级成本、不创建材料物品行，SIGKILL 后稳定保留且 schema v73；此前 phase 117 3 条含无 schema 改动的 Alpha 神装 `cs_alphaEquip_up_equip 0x4915` / `0x4916` 拒绝路径不写库、四行 `item_equip` 落库与替换清旧、SIGKILL 后 `0x296D`/`0x4910` 与 DB 保留且 schema v73；此前 phase 116 3 条含 schema v73 的 Alpha 神装 `cs_alphaEquip_inlay_diamond 0x4913` / `0x4914` 拒绝类型不匹配不改状态、神装 40001/40003 镶嵌芯片落 `item_alpha_diamond` 两行、SIGKILL 后 `0x4910` 与表行保留且 schema v73、回拨 v72 删表启动自动重建空表且 `item` 四行保留；此前 phase 115 2 条含无 schema 改动的 Alpha 神装 `cs_alphaEquip_bagList 0x490D` / `0x4910` 返回 Type 125/126/131 三件物品与模板属性、SIGKILL 后保留且 schema v72；此前 phase 114 4 条含 schema v72 Alpha 精灵巨化经验 `cs_alphaGer_up_enormous_exp 0x48C7`，拒绝 1/2/4/5 不改 DB/背包、2×33115→exp1000/level2 落 `ger` 三列并余 1 颗、SIGKILL 后保留且最后 33115 使 exp1500/level2 并删 `item` 行、2024×33117 封顶 exp20232050/level150、满级回 3、再次 SIGKILL 保留、回拨 v71 `ger` fixture 无三列启动自动迁移 v72 且旧行读 0/0/0；此前 phase 113 现 5 条含无 schema 改动的 Alpha 精灵 `cs_alphaGer_bagList 0x48A9` / `cs_alphaGer_attr 0x48AD` / `cs_alphaGer_up_fight 0x48B1` / `cs_alphaGer_down_fight 0x48B3`，38010 bagList 只出 8 星与 101/102、拒绝路径不动 `role_formation`、上阵槽 2 落库、SIGKILL 保留与换槽 1 顶替、再 SIGKILL 下阵删行且二次下阵回 2、最终 SIGKILL 保留 38010 且 schema v71；此前 phase 112 6 条含 schema v71 阵型装备洗炼 `cs_formationequip_refine_attr 0x46B7` / `cs_formationequip_refine 0x46B9` / `cs_formationequip_confirm_attr 0x46BA` 初始双属性与拒绝 2/3/2 不扣 20325、单次精炼扣 5 颗确认写 `item_formation_attr` 槽 2、十连候选落 `item_formation_refine`、SIGKILL 后 0x46B7 回放十候选并确认 choice10 写槽 2 清 pending、第二次 SIGKILL 槽 2 保留且缺料回 4、v70→v71 迁移重建两表；此前 phase 111 7 条含 schema v70 Z 纯晶 `cs_zequip_refine_attr 0x29C2` / `cs_zequip_refine 0x29C4` / `cs_zequip_confirm_attr 0x29C5` / `cs_zequip_advance 0x29C0` 初始四槽属性与拒绝 1/2/2/1 不扣 20134、单次精炼扣 5 颗确认写 `item_z_attr` 槽 1、十连候选落 `item_z_refine`、SIGKILL 后 0x29C2 回放十候选并确认 choice10 写槽 1 清 pending、第二次 SIGKILL 槽 1 保留且缺金币升阶回 3、补 10,000,000 金币后 17401×6→17501×1 且精炼槽覆盖迁移 `item_z_attr`、最终 SIGKILL 17501/属性/金币保留且重放升阶回 1、schema v70；此前 phase 110 7 条含 schema v69 日常奖励面板 `cs_daily_get_list 0x2AF9` / `cs_daily_draw 0x2AFD` 非法 type 0/3 回 2、title 领 100 徽章并重复回 3、day1 20001/20002×3+1000 徽章落库 `role` 三列、SIGKILL 后已领状态与 schema v69 保留、SQL 回拨后 day2 发精灵 5130+20012×2+300 钻石并推 0x28EA 落 DB、SIGKILL 后保留、generic=30→31 与 90→31 回绕；此前 phase 109 5 条含无 schema 改动的专属装备标记/升级 `cs_exclue_equip_flag 0x27A0` / `cs_exclue_equip_levelup 0x2985` 拒绝 1/2/3、star4 两颗石头 level2/exp10→level3/exp30 落库与 0x2984 预推、SIGKILL 后 level/exp/石头数/flag1 保留与缺料回 3、SQL 置 level100/exp113259 后回 4 不扣石头、再次 SIGKILL 保留且仍回 4 与 schema v68；此前 phase 108 2 条含无 schema 改动的飞机装备加载 `cs_plane_item_equip 0x5B09` 空账号回 0 行、装备 23201@(6,2)/23202@(7,4) 后回两条 EquipRecord 且 DB `plane_equip` 匹配、SIGKILL 后保留与失效行过滤；此前 phase 107 4 条含无 schema 改动的技能宝石批量合成 `cs_diamond_batch_combine 0x5471` 拒绝空/重复 4、未知/末级 2、零金币 5、SQL 置 15000 后部分回 8 落库 3×3102+5000 金币、再置 55000 用 [3102] 合成 3201 扣 50000、SIGKILL 后保留与单枚 3201 回 3；此前 phase 106 3 条含技能宝石合成 `cs_diamond_combine 0x5462` 拒绝 2/4/3/5、3×3101+10000 金币→3102 落 `item` 行与 `role.gold` 15000、SIGKILL 后保留与缺 3101 回 3；此前 phase 105 2 条含无 schema 改动的装备兑换 `cs_item_x_get 0x29A2` 拒绝 2/3/4/5/6、两次键石 7010→7020/7040 各扣 500 钻石、mode 6/7/9 四件 7 星换 10719/10725/10750、mode 8 四件 Type47..55+100 点券换 15813 与缺材料回 4、钻石/点券/`item_rank` 10715=5 与 SIGKILL；此前 phase 104 3 条含无 schema 改动的一键换装 `cs_item_auto_up_equip 0x2990` 未知 ger/mode5 回 1、100 级精灵 1/2/4 与训练师 1/2 槽位选择、10857/5014/5013/17502/17501/15507/6010 落库与 SIGKILL；此前 phase 103 4 条含无 schema 改动的装备退化 `cs_item_down_rank 0x29A4` 拒绝 3/5/5/2、10201 rank2→1→0 落库/删除并叠到 2 星装备箱 12×2、5005 rank5 保留与 SIGKILL；此前 phase 102 5 条含无 schema 改动的宝物精炼 `cs_item_eat 0x2989` 拒绝 5/5/3/3/3/2/3/4/3/3/3、10102 吃 10308+10309→exp20/rank1、Star5 10502 吃两份→exp20/rank0、吃预置 exp50 的 10312→exp80/rank1 并清材料 `item_exp` 行、装备行 10305/满阶 10303/SIGKILL；此前 phase 101 5 条含无 schema 改动的符石吞噬 5/8/3/4/3/2 拒绝、5002→exp9/level2、rank1 5004→exp27/level3、5031/5032/5033 封顶 level10/exp990 与满级回 6、essence 5048+5049→exp600/level3、`item_level`/`item_exp`/装备行/SIGKILL；此前 phase 100 5 条含 v67→v68 `item_rank_over_tim` 迁移、super_equip 10837 rank1→2/exp35000、blackgold 13002 rank0→2/exp200、10837 封顶 rank100/exp20010000、装备记录/SIGKILL；此前 phase 99 3 条含符文传奇锻造 5037→5063/5057→5061、rank/level/exp/equip 重键、32066/32067×200 消耗/SIGKILL；此前 phase 98 4 条含 v66→v67 `item_exp` 迁移、rune rank+rank+1 与 exp→level2、金币/材料/SIGKILL；此前 phase 97 3 条含三表神赐锻造、rank 1..100 重键、材料/SIGKILL；此前 phase 96 3 条含 v65→v66 迁移、costtype 1/2/5、legend/SIGKILL；phase 95 3 条含完美精炼 10→11/SIGKILL；phase 94 3 条含 10719→10769 重键/SIGKILL；phase 93 5 条含 v64→v65 迁移、升品消耗/SIGKILL；phase 92 4 条含 v63→v64 迁移、升星消耗/SIGKILL；phase 91 5 条含 v62→v63 迁移与附魔覆盖/SIGKILL、phase 90 5 条含 v61→v62 迁移、单次/一键/精灵一键强化；含 SIGKILL 重启、旧库迁移、默认 6v6 入口与
  `PKQ_TEAM_BATTLE=0` 回退、M46f 觉醒、M46g 奖章（含复核 phase 81）、M46i
  天赋树/训练师专精、M47 幻影队伍、M48 职业修为/战斗技能与 M49a 战斗接入、
  M13 13.7 战报/回放持久化）
- `stub_report.py --no-log`：407 implemented / 849 stubs
- 当前代码基线：M54 A3 切片 32 完成 `PM_FriendshipCompetitionManager` 友谊比拼 21 条取证冻结（`0x58ad info→0x58b0`、`0x58b1 create→0x58b2`、`0x58b5 all_team→0x58b7`、`0x58b8 search→0x58b9`、`0x58ba join→0x58bb`、`0x58bc invite→0x58bd`、`0x58be answer→0x58bf`、`0x58c1 commit_task→0x58c2`、`0x58c4 reward→0x58c6`、`0x58c7 bountyTask_info→0x58c9`、`0x58ca bountyTask_commit→0x58cb`、`0x58cc boss_red→0x58cd`、`0x58ce boss_info→0x58d0`、`0x58d1 boss_open→0x58d2`、`0x58d3 boss_active→0x58d4`、`0x58d5 boss_fight→0x58d6`、`0x58d7 boss_box→0x58d8`、`0x58d9 boss_give→0x58da`、`0x58db boss_view_other→0x58dc`、`0x58dd kick_info→0x58de`、`0x58df kick→0x58e0`，另推送 `0x58b4 msg`/`0x58c0 notice` 与客户端 `0x58c3`，其中 info+3/all_team+2/reward+2/bountyTask_info+2/boss_info+2 五组非连续应答未登记；入口 `xml/activity` 第 19 行 `activity_id=18`「友谊比拼」经 ActivityEntryAll/Home 创建 `PM_NodeFriendshipCompetitionEntrance`，启动与入口发 `0x58ad`，可见性由 info 的 startTime/endTime 判定；配表仅 `friendship_competition` 7 行任务、`secretplace_boss` 10 行展示、规则 840/865 与邮件 1193/1194/1195/1219/1220 文案，缺活动时钟/10 人团与 6h CD/每日任务奖励/Boss 数值/两列里程碑奖励档位/邮件附件与发奖状态；服务端 21 条全为 generated stub 且相邻营地 17 条、保卫营地 9 条也全是 stub，Role/Catalog/repository 无团队/Boss/赛季状态，21 条保留 generated stub，移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线 575/538/407-849 不变，见 `M18_GROWTH.md` §4.35），叠加此前 M54 A3 切片 31 完成 `PM_FishingMatchManager` 钓鱼大赛 5 条取证冻结（`0x5655 cs_fishingCompetition_info→0x5656`、`0x5657 cs_fishingCompetition_rod_open→0x5658`、`0x5659 cs_fishingCompetition_rod_close→0x565a`、`0x565b cs_fishingCompetition_rank→0x565d`、`0x565f cs_fishingCompetition_reward→0x5661`，另推送 `0x565e sc_fishingCompetition_finishTarget`；入口 `xml/functions`/`courtmoudle` type 828（90 级）与启动自动 `0x5655`/Court/Proving/FunctionManager 的 `0x33c` 分支可达；配表仅 `xml/fishingmatch` 8 条 preview 鱼类与 11 档无奖励道具的排名展示区间、`xml/fishing` 静态鱼竿/鱼篓/渔场与 `xml/item/item` 33060..33067 Type 92 特殊鱼，规则 828 只写周末 10:00-12:00/目标鱼种数量/按完成用时排行/邮件发奖，缺场次与目标排期、咬钩概率/权重、11 档排名奖励、邮件发奖状态且普通钓鱼 `PM_FishManager` 9 条也全为 generated stub，Role/Catalog/repository 无钓鱼与比赛状态，两组非连续应答及 `0x565e` 推送未登记，5 条保留 generated stub，移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线 575/538/407-849 不变，见 `M18_GROWTH.md` §4.34），叠加此前 M54 A3 切片 30 完成 `PM_EatKingManager` 干饭王 10 条取证冻结（`0x4b01 cs_foodie_time→0x4b02`、`0x4b03 cs_foodie_info→0x4b04`、`0x4b05 cs_foodie_start→0x4b06`、`0x4b07 cs_foodie_eat→0x4b08`、`0x4b09 cs_foodie_end→0x4b0a`、`0x4b0b cs_foodie_task→0x4b0d`、`0x4b0e cs_foodie_commit_task→0x4b0f`、`0x4b10 cs_foodie_buy_count→0x4b11`、`0x4b12 cs_foodie_rank→0x4b14`、`0x4b15 cs_foodie_reward→0x4b17`，无推送；入口为主界面小游戏 `0x62ee` gameType=3 → `PM_EatKingEntrance`（等级 ≥120 且活动窗口内）→ `task/info` 打开 `PM_LayerEatKingMain`；配表仅 `foodie_resource` 3 主题资源/`foodie_task` 6 条任务与次数/`foodie_language` 74 条气泡文案，规则 886 仅列 VIP1/2/5/10/15 免费次数与 5 分钟/500 分/60000 分门槛，缺活动时钟、完整 VIP 与购买价格、食物正负分/加倍/中毒概率、任务进度、全服排行/奖励邮件状态；服务端 10 条 stub 只回全 0 或空表、3 组非连续应答未登记且 Role/Catalog/repository 无状态，10 条保留 generated stub，移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线 575/538/407-849 不变，见 `M18_GROWTH.md` §4.33），叠加此前 M54 A3 切片 29 完成 `PM_CrossFogManager` 迷雾探索 14 条取证冻结（`0x62d4/0x62d6/0x62d8/0x62da/0x62dd/0x62e0/0x62e3/0x62e6/0x62e8/0x62ea/0x62ec/0x62ee/0x62f2/0x62f5`，应答 `0x62d5/0x62d7/0x62d9/0x62db/0x62de/0x62e1/0x62e4/0x62e7/0x62e9/0x62eb/0x62ed/0x62ef/0x62f3/0x62f6` 及推送 `0x62f1/0x62df`；入口为主界面小游戏 `0x62ee` gameType=1 与规则等级 >80/VIP >3，配表仅 `xml/crossfog` 4 张静态表（50 关速度/5 场景无敌/32 成就/7 排行奖励），缺活动时钟/票数价格/落物障碍/积分随机/排行称号状态且客户端本地实时飞行，服务端 stub 多不写应答或全 0 占位，Role/Catalog/repository 无状态，14 条保留 generated stub，移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线 575/538/407-849 不变，见 `M18_GROWTH.md` §4.32），叠加此前 M54 A3 切片 28 完成 `PM_FarmerBattleManager` 农场大作战 14 条取证冻结（`0x4a39/0x4a3b/0x4a3d/0x4a3f/0x4a41/0x4a43/0x4a45/0x4a47/0x4a49/0x4a4c/0x4a4f/0x4a51/0x4a55/0x4a57`，应答 `0x4a3a/0x4a3c/0x4a3e/0x4a40/0x4a42/0x4a44/0x4a46/0x4a48/0x4a4b/0x4a4e/0x4a50/0x4a52/0x4a56/0x4a59` 及 push `0x4a54/0x4a5a`；入口经大冒险邀请与主界面小游戏 `0x62ee`/`PM_FarmerBattleEntrance`（等级 120），配表只有 `xml/farmbattle` 的 resource 7 行/charge 3 行/buff 87 行（7 主题 UI 与充值 buff），规则 885/邮件 1235–1280 缺体力/三区产出/贡献榜/战报/8 组领奖/活动时钟数值，服务端 `0x62ee` 空列表、`0x29ec` 无 `0x29ed` 应答、`0x4a3a` 全 0 窗口且三组非连续应答/两 push 未登记，双阵营共享状态与 Role 状态全无，14 条保留 generated stub，移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线 575/538/407-849 不变，见 `M18_GROWTH.md` §4.31），叠加此前 M54 A3 切片 27 完成 `PM_TwinsManager` 双子副本 14 条取证冻结（`0x3c29/0x3c2b/0x3c2d/0x3c38/0x3c3a/0x3c3c/0x3c3e/0x3c40/0x3c45/0x3c49/0x3c4e/0x3c4f/0x3c51/0x3c56`，应答 `0x3c2a/0x3c2c/0x3c2e/0x3c39/0x3c3b/0x3c3d/0x3c3f/0x3c41/0x3c46/0x3c4a/0x3c53/0x3c50/0x3c52/0x3c57` 及 push `0x3c2f/0x3c44/0x3c54`；入口 type 709「双子」60 级与 `taskFunctionJump(0x2c5)`，规则为 10 人跨服 2 阶段 4+2 首领/专精倍率/血量免疫换位/40 分钟/5 档伤害排名宝箱，但 `initAirCraftTemplete`/`initDragonIslandTempLete`/`initDragonBoxTemplete` 均为 `return 1` 空实现且无 `xml/twins*` 配表，战场/矿点/玩家/榜单/奖励全部服务端下发，Role 无状态，14 条保留 generated stub，移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线 575/538/407-849 不变，见 `M18_GROWTH.md` §4.30），叠加此前 M54 A3 切片 26 完成 `Proto_maze` 究极之洞（迷宫）10 条取证冻结（`0x61a9/0x61ab/0x61ad/0x61b1/0x61b3/0x61b9/0x61bb/0x61bd/0x61c1/0x61c4`，应答 `0x61aa/0x61ac/0x61ae/0x61b2/0x61b4/0x61ba/0x61bc/0x61be/0x61c2/0x61c5` 及 push `0x61b5/0x61b6/0x61b7/0x61b8/0x61bf/0x61c0/0x61c3`；入口为 `guandu_map` keyPoint `100000 究极之洞 buildingType=870` 与 `taskFunctionJump(0x366)`，type 819 归 `PM_MMOCampaignInterface`；`xml/maze` 6 表仅 210 张 15×25 静态地形/摆件模板与文案资源，缺层数/mapID 生成、怪物/Boss/宝箱/商店/对话/生存计步与周榜奖励数值，Role 无迷宫状态，10 条保留 generated stub，移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线 575/538/407-849 不变，见 `M18_GROWTH.md` §4.29），叠加此前 M54 A3 切片 25 完成 `Proto_campDefense` 保卫营地 9 条取证冻结（`0x6271/0x6278/0x627a/0x627c/0x6280/0x6282/0x6285/0x6287/0x628a`，应答 `0x6277/0x6279/0x627b/0x627d/0x6281/0x6283/0x6286/0x6289/0x628b` 及 push `0x627e/0x627f`；入口挂在未实现的友谊竞赛 `0x58b0` 面板并依赖营地/营地币，缺 Boss 属性/阶段时钟/技能触发/奖励与营地币经济，9 条状态全由服务器驱动且需营地成员共享 Boss，9 条保留 generated stub，移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线 575/538/407-849 不变，见 `M18_GROWTH.md` §4.28），叠加此前 M54 A3 切片 24 完成 `PM_CampaignManager` 冒险/战役 14 条取证冻结（`0x3fad/0x3faf/0x3fb1/0x3fb3/0x3fb6/0x3fb8/0x3fba/0x3fbc/0x3fbe/0x3fc1/0x3fc4/0x3fc6/0x400e/0x400f`，另推 `0x3fb5`；入口 type 303 1 级可达但普通战斗/扫荡/快速/章节领奖/查看章节/背包满 8 条无调用点、战斗 UI 空实现，`campaign_chapter` 无 boss/coin/exp 行，缺失挂机速率/上限/tri/quick/elixir/raid/rank 数值且 Role 无战役状态，14 条保留 generated stub，移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线 575/538/407-849 不变，见 `M18_GROWTH.md` §4.27），叠加此前 M54 A3 切片 23 完成 `PM_AdvBossMananger` 挑战 Boss 7 条取证冻结（`0x3f49/0x3f4e/0x3f50/0x3f52/0x3f55/0x3f57/0x3f59`，另推 `0x3f54`；入口 type 304/15 级可达，协议/规则可读但无 Boss/伤害/碎片奖励/VIP 购买配表，客户端 `21000112` 本地化 JSON 缺失且 `0x3f5a` 未注册，Role 无挑战状态，7 条保留 generated stub，移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线 575/538/407-849 不变，见 `M18_GROWTH.md` §4.26），叠加此前 M54 A3 切片 22 完成 `PM_DimensionSpaceManager` 次元空间 10 条取证冻结（`0x5d5d/0x5d5f/0x5d61/0x5d63/0x5d65/0x5d68/0x5d6a/0x5d6d/0x5d6f/0x5d71`，入口 type 851/20 级但 `createEntryDialog` 返回 0，无任何本地 XML 配表，仅 `xml/function_rule` 851 中文规则，缺难度/怪物/能量强化/奖励池/扫荡/刷新/排行榜数据且 Role 无次元空间状态，10 条保留 generated stub，移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线 575/538/407-849 不变，见 `M18_GROWTH.md` §4.25），叠加此前 M54 A3 切片 21 完成赏金/史诗副本 `PM_BountyManager` 5 条真实实现（`0x3bc7 cs_bounty_self_info → 0x3bc8`、`0x3bca cs_bounty_changllenge → 0x3bcb`、`0x3bcc cs_bounty_buy_times → 0x3bcd`、`0x3bce cs_bounty_buy_get_reward → 0x3bcf`、`0x3bd3 cs_bounty_get_unlock → 0x3bd4`；入口 type 837 史诗副本 30 级；`Catalog` 解析 `xml/bounty/bounty_dungeon` 30 boss 与 `xml/bounty/bountyrreward` 30 组奖励，复用章节 boss 副本走标准战斗管线；schema v85 新增 `role_bounty_state/role_bounty_tier/role_bounty_unit` 三表 + v84→v85 迁移；`vertical_slice` 3 步 + `persistence_check` phase 138 三条；基线 575/538/407-849，见 `M18_GROWTH.md` §4.24），叠加此前 M54 A3 切片 20 完成王者争霸（华丽大赛）`PM_LayerKingRaceInterface` 余量 7 条取证冻结（`0x3483/0x3487/0x3489/0x348d/0x348f/0x3491/0x3498`；`createEntryDialog` 恒返回 0 原 UI 不可达，`xml/race` 与 `function_rule` 208 规则互相矛盾且无赛程/报名/分组/竞猜赔率/邮件奖励配表，服务端仅有 M36 空赛季与演示淘汰赛，余 7 条保留 generated stub，移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线 572/535/402-854 不变，见 `M18_GROWTH.md` §4.23），叠加此前 M54 A3 切片 19 完成极限挑战 `PM_ExtremeFightManager` 7 条与无尽之塔 `PM_EndlessTowerManager` 10 条取证冻结（入口 type 838/95 级可达且有 `exchapter` 50 关 + `exchapterreward` 两榜 19 档，但依赖双人组队/镜像/双榜排行且缺赛季周期、次数价格、镜像刷新、助战奖励池与发奖状态；无尽之塔无 `functions`/`courtmoudle` 条目、`initConfig` 空实现、无任何配表，全服累计/排行/商店/增益/次数均由协议下发；17 条保留 generated stub，移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线 572/535/402-854 不变，见 `M18_GROWTH.md` §4.22），叠加此前 M54 A3 切片 18 完成 `PM_3v3MatchInterface` 三条展示查询取证冻结（`0x34bd cs_team_pk_info → 0x34c0 sc_team_pk_close`/push `0x34be sc_team_pk_open`、`0x34c6 → 0x34c7 cs_team_rank`、`0x34c9 → 0x34ca cs_team_record`；纯跨玩家 3v3 赛季/排行/他人战报流，缺赛季/匹配/奖励/价格配置且 `role_info` teamPk 字段与 `0x27b0/0x27b1/0x27b2`、同 owner 写接口均未实现，无代码/schema 改动，移入 `M54_CLOSURE_SCOPE.md` §6；`vertical_slice` 572 / `persistence_check` 535 / `stub_report` 402/854 不变，见 `M18_GROWTH.md` §4.21），叠加此前 M54 A3 切片 17 完成 `PM_MapHallsManager` 道馆系统 9 条取证冻结（`0x5eec/0x5eed`、`0x5eee/0x5eef`、`0x5ef0/0x5ef1`、`0x5ef2/0x5ef3`、`0x5ef4/0x5ef5`、`0x5ef6/0x5ef7`、`0x5ef8→0x28cb`、`0x5ef9/0x5efa`、`0x5efb/0x5efc`；配表仅 `xml/halls` 8 条展示字段，缺馆主/首席弟子/学徒跨角色占位、挑战/拜师与每日收益数值、`PM_LeagueContestManager` 赛季前置，无代码/schema 改动，移入 `M54_CLOSURE_SCOPE.md` §6；`vertical_slice` 572 / `persistence_check` 535 / `stub_report` 402/854 不变，见 `M18_GROWTH.md` §4.20），叠加此前 M54 A3 切片 16 双打联赛 `0x502a/0x52d3/0x52d8/0x52db/0x52dd/0x52df/0x52e1/0x52e3/0x52e7/0x52e9`（`0x502a cs_generalteam_info → 0x502b` solo 队伍、`0x52d3/0x52d8 cs_doublematch_lineup/update_lineup → 0x52d4/0x52d9` 阵容回显与排序保存、`0x52db cs_doublematch_sign → 0x52dc` 确定性镜像 2v2 + post-push `0x52ec {u16 4,4×PM_DoubleBattleRole 行,u8 flag0,u8 flag1,structDatas,u32 timestamp}`、`0x52dd cs_doublematch_cancel → 0x52de`、`0x52df cs_doublematch_times_buy → 0x52e0` 10000+5000 金币阶梯与 max 20、`0x52e1 cs_doublematch_roleinfo → 0x52e2`、`0x52e3 cs_doublematch_rankinfo → 0x52e4`、`0x52e7 cs_doublematch_record_list → 0x52e8` 最新在前分页、`0x52e9 cs_doublematch_replay → 0x52ea`；解析 `xml/doublebattle` 7 段位并 `Catalog::ResolveDoubleBattleRank` 推导 rankType/rankLevel；`Role::double_battle` + `role_double_battle_state/lineup/record` 三表 + v83→v84 迁移，记录裁剪 20 条、整份 `Role` 快照回滚 + `SaveDoubleBattle` 同事务；`frame.hpp` 显式登记十组 cmd→resp，`main.cpp` self-test 覆盖），叠加此前 M54 A3 切片 15 精灵特训 `0x5bcd/0x5bcf/0x5bd1/0x5bd3/0x5bd5`（`0x5bcd cs_special_training_info → 0x5bce`、`0x5bcf cs_special_training_refresh → 0x5bd0`、`0x5bd1 cs_special_training_fight → 0x5bd2`、`0x5bd3 cs_special_training_study → 0x5bd4`、`0x5bd5 cs_special_training_retrieve → 0x5bd6`；解析 `xml/sPractice` 7 营地与 `xml/sPractice/instructor` 46 教官池（含 10001..10007 终极教官占位）；资格 = importance ≥ 73（粉/闪光 73、暗金 74）；`info` 回 `{u64 gerUID,u16 roomCount, room×{u8 id,u16 masterCount,(u32 instructorId,u32 monsterTid,u8 quality,u16 rewardCount+WriteRewardValue,u16 costCount+WriteRewardValue,u8 active)×n,u16 buffCount+((u32 instructor,u32 stack)×n),u32 proficiency,u32 threshold,u8 level},u32 retrieveCost=20,u32 refreshCost=50,u32 next_refresh}`，满 100 熟练营地切单终极教官 3 奖励；`refresh` 请求 `{u8 roomId,u64 gerUID,u32 token}` 扣 50 钻重摇单营地并校验 `token == next_refresh`；`study` 请求 `{u8 roomId,u32 instructorId,u64 gerUID}` 消耗 1×20323 累加 10 熟练/层（前置 31→11、32→12、42→41，满级 100/10 级，门槛或满级回 5）；`retrieve` 请求 `{u8 roomId,u32 instructorId,u64 gerUID,u16 count}` 按 20 钻/层取回 buff；`fight` 请求 `{u8 roomId,u32 instructorId,u64 gerUID,u32 token}` 走 5020 确定性 1v1 回 structDatas，胜利隐藏教官并给 1（终极 3）×20323；状态码 1 成功/0 非法或过期/2 钻不足/4 道具不足/5 满级或前置未达；全部变更整份 `Role` 快照回滚 + `SaveSpecialTraining` 同事务 + pre-push `0x5BCE`；schema v83 四表 `role_special_training_state(role_id,next_refresh,roll)`/`role_special_training_camp(role_id,room_id,ultimate_available)`/`role_special_training_master(role_id,room_id,slot,instructor_id,monster_tid,quality,active)`/`role_special_training_buff(role_id,ger_id,room_id,instructor_id,stack)` + v82→v83 迁移；`frame.hpp` 显式登记五组 cmd→resp，`main.cpp` self-test 覆盖），叠加此前 M54 A2 切片 14 精灵皮肤 `0x28bc/0x28f6/0x28d1`（`0x28bc cs_ger_skin_list → 0x28bd`、`0x28f6 cs_ger_skin_select → 0x28f7`、`0x28d1 sc_ger_skin_unlock` 推送；schema v82 在 `ger` 增 `skin_id` 并新增幂等 `role_ger_skin(role_id,skin_id)` + v81→v82 条件 ADD COLUMN/迁移；解析 `xml/SuperGer_Skin` 42 行（39 个有效 skin）与 `xml/SuperGer_Skin_2` 39 行 `skinid→ger_id`、`xml/gertype_remap` functionid 834 34 条暗金映射；list 请求 `{u64 gerUID}` 回 `{u64 gerUID,u16 skinCount+u32 ids,u16 stateCount+u32 states}`（0 未拥有/1 已拥有/2 当前选择），未知/畸形回 `{u64 0,u16 0,u16 0}`；select 请求 `{u64 gerUID,u32 skinID}` 校验本人精灵、已拥有与类型/暗金 remap 匹配，成功回 `{u8 1,u64,u32}`、失败仅 `{u8 2}`，`skinID=0` 回默认；`cs_item_use 0x2979` 支持 12 字节真实布局 `{u64 uid,u32 count}`（兼容旧 16 字节经验药），Type-19 皮肤物品（1001..1381 且在表内）要求 count=1、未拥有、持有 Stack=1 物品，成功消耗 1、写 `role_ger_skin`、同事务 `SaveGerSkins`、push `0x28d1 {u32 skinID}` 并回 `{u8 1,u64 uid,u32 count}`，重复使用回 `{u8 2}` 不扣；`WriteGerSnapshot`/Alpha 同步输出 `ger.skin_id`；整份 `Role` 快照回滚；`0x28f6 cs_ger_set_body` callers=0 与 `0x2900 cs_ger_skin_unlock` id 冲突冻结于 `M54_CLOSURE_SCOPE.md` §6），叠加此前 M54 A2 切片 13 队伍标签/图标 `0x28c0/0x28c2/0x28c4/0x28c6/0x28cf cs_ger_*` 5 条（通用 `request+1`：`0x28c0→0x28c1/0x28c2→0x28c3/0x28c4→0x28c5/0x28c6→0x28c7/0x28cf→0x28d0`；schema v81 新增幂等四表 `role_team_tag_state(role_id,now_tag,max_tag)`/`role_team_tag(role_id,tag,icon_id,saved,formation_type)`/`role_team_tag_member(role_id,tag,kind,pos,ger_uid)`/`role_team_tag_entry(role_id,tag,kind,member_pos,entry_kind,ord,entry_pos,entry_uid)` + v80→v81 迁移；修正 `protocol.yaml` 对 `0x28c4` 的单字节误描述，按客户端反编译实现整份编队快照上传（主 8 席 + 副官 128 席 + 道具/奖章条目 + formationType），`saved_tag 0x28cf` 回放同形快照（副官钻石计数恒为 u16 0），`set_icon 0x28c0` 覆盖 tag→icon 并回空包，`buy_tag 0x28c2` 仅接受 `tag==max` 且 <10、扣本地闭环常量 100 钻石并推货币/消费任务，`change_tag 0x28c6` 重置编队/装备/奖章归属后按快照穿回并回 `{u8 status}+上阵行+副官行+u8 formation_type`；`WriteGerPosListPayload` 尾部追加 `now_tag/max_tag/iconCount+图标行`；所有变更整份 `Role` 快照回滚 + `SaveTeamTags` 同事务；`0x28f6 cs_ger_set_body` callers=0 取证冻结于 `M54_CLOSURE_SCOPE.md` §6），叠加此前 M54 A2 切片 12 精灵养成 `0x571D..0x5747 cs_petRaise_*` 15 条（15 组非连续 cmd→resp 显式登记 `frame.hpp`/`main.cpp`；解析 `xml/pet/` 9 张 TSV 的 `pet_ger` 51 行/22 基础形态、`pet_ger_exp` 2..100 级累计成长、`pet_ger_map` 3 地图、`pet_ger_eat` 11 果实、`pet_ger_effect` 7 效果、`pet_ger_uprank` 29 条进化边与 3 条中文条件、`pet_ger_unlock_ground` 4 场地 4/8/12 进化门槛、`pet_ger_raise_reward` 10 档积分奖励、`pet_ger_rank_reward` 5 档排名奖励；schema v80 新增幂等三表 `role_pet_raise(role_id,end_time,adv_total,evolved_count,current_scene,current_pet)` / `role_pet_raise_scene(role_id,scene_id,unlocked,status,adv_status,adv_map,adv_pet,adv_end,adv_cost,adv_free)` / `role_pet_raise_pet(role_id,pet_uid,ger_id,level,growth,satiety,satiety_end,feed_count,quality,obtained_at,attr1..attr5,scene_id,scene_slot)` + v79→v80 迁移；`info 0x571D→0x5722` 回 `{u8 state,u16 scene_count,场景块,u32 end_time,u16 evolved,u8 current_scene,u16 current_pet,u16 current_ger,u8 current_quality}`；`get_pet 0x5723→0x5724` 空手基础形态或 32132/32133 蛋随机池领宠、单场 4/总 80 上限；`free 0x5725→0x5726`；`feed 0x5727→0x5728` 饱食度/成长/喂养次数/属性果随机属性与 effect1/2 百分比；`upgrade_info 0x5729→0x572A` 三条中文条件筛选索引；`upgrade 0x572B→0x572C` 五属性 +5×min(5,quality+1)、quality+1、ger_id 转目标、evolved_count+1；`all_pet/my_pet/pet_master/rank` 面板帧；`adventure 0x573A→0x573B` map_id×3600s 与 `adventure_award 0x573C→0x573D` 金币/蛋/果实/成长/adv_total；`end_reward 0x5743→0x5744` 场景积分 Σgrowth/10 查奖励表并清场；`unlock_scene 0x5745→0x5746` 与 `replace 0x5747→0x5748`；所有变更整份 `Role` 快照回滚 + `SavePetRaise` 同事务 + 道具/货币推送），叠加此前 M54 A2 切片 11 协调训练师 `cs_balancetrainer_info 0x54D8 → 0x54D9`、`cs_balancetrainer_levelup 0x54DA → 0x54DB`（schema v79 新增幂等 `role_balance_trainer(role_id,ger_type,position_id,level,exp)` + v78→v79 迁移；解析 `xml/profession_coordination` 的 `position_to_ger` 57 模板/每模板 5 部位、`position_level` 6 部位 × 0..100 级（level0 需 80 经验、cap 5/10/…/100、attr_type 37..42、attr_value 0..511）、`ger_exp`（importance×品质→经验，70 品质 0=10）、`item_exp`（33109..33114 按部位突破石），并在 `xml/general`/`supergeneral` 补 `GerProto.importance`；`info` 回 `{u16 count, count × {u32 gerTypeID,u32 tableID,u16 bodyCount, bodyCount × {u32 positionID,level,level_max,exp,next_level_exp,PM_RewardInfo,u8 attrType,u64 attrValue}}}`；`levelup` 请求 `{u32 gerTypeID,u32 positionID,u16 materialCount,count×u64 materialUID}`，材料须为本人品质 0 level≤1 且主表 7★ importance≤70 非闪光/神格/幻影且不在主阵/幻影队/重复，按 `ger_exp` 累加并沿用客户端 `getNewLevelByAddExp` 跨级/block cap 截断，空材料仅在 `level==level_max`（<100）消耗对应 33109..33114 突破石 1 颗升入下一块；应答失败仅 `{u32 status}`（2 通用/3 满级）、成功 `{u32 1,u32 gerTypeID,u32 positionID,PM_BT_BalanceGer}`；成功后逐只 `0x28BE` 删材料/道具计数推送/`PushItemCounts`，整份 `Role` 快照回滚并同事务 `SaveBalanceTrainer`；`frame.hpp` 显式登记两组 cmd→resp，`main.cpp` self-test 覆盖），叠加此前 M54 A2 切片 10 饲育 `cs_trainerRear_brief 0x41A1 → 0x41A2`、`cs_trainerRear_info 0x41A3 → 0x41A4`（重写 B3 占位）、`cs_trainerRear_insert 0x41A6 → 0x41A7`、`cs_trainerRear_mature 0x41A8 → 0x41A9`、`cs_trainerRear_accelerate 0x41AA → 0x41AB`（schema v78 新增幂等 `role_brood(role_id,kind,slot,parent1_type,parent1_quality,parent2_type,parent2_quality,egg_item_id,finish_at,duration)` + v77→v78 迁移，解析 `xml/item/egg_cultivate` 21 条产蛋配方与 21 条孵化时长，`BroodSeatCapacity` 按 `xml/item/trainer_career` 饲育等级开 0/2/3/4/6/8 席；brief 回 `{produceState,broodState}` 完成席数+1，info 按 kind 回槽位行 `{sortIdx,kind,entries,finish_at,duration}`（产蛋 2×`{u32 type,u8 quality}`、孵蛋 `{u32 eggID,u8 1}`）；产蛋 insert 需 2 只 oneself 资质 0 非经验卡/闪光/主阵/幻影/家园亲本且不同，消耗双亲并 `0x28BE` 删行、按星级配表时长写席；孵蛋 insert 需持有 Type 19 蛋并消耗 1，按 `<egg>` 时长写席；mature 未完成回 3，产蛋按配方 itemid 池用 `CombineNextSeed`/`mt19937_64` 滚 1 蛋并 `PushItems`（新栈 `0x2975`），孵蛋按 `xml/general` 星级池（排除 Type 2..9）产出资质 0 新精灵并 `PushGersNew`/`0x28EA`，上限 200 只回 4；accelerate 按 5 钻石/分钟扣 `role.diamond`/`PushCurrency` 并回显新完成秒（clamp 当前时间），未完成/钻石不足/零分钟规则齐备；均整份 `Role` 快照回滚并同事务 `SaveBrood`；`frame.hpp` 显式登记五组 cmd→resp，`main.cpp` self-test 覆盖），叠加此前 M54 A2 切片 9 完成 `Proto_soulEquip` 链 7 条取证冻结（`0x60E1/0x60E3/0x60E5/0x60E7/0x60E9/0x60EB/0x60EF` 客户端入口可达但仅 `xml/soulequip_book` 白名单，缺词条数值/随机池/萃取产物/重做次数表，成本 12601/12602/12603 硬编码，无 handler/schema 改动，移入 `M54_CLOSURE_SCOPE.md` §6；`vertical_slice` 547 / `persistence_check` 500 / `stub_report` 359/897 不变），叠加 M54 A2 切片 8 闪光分支升阶（无 schema 改动，`Catalog::IsSuperGerRankBranchUpTarget(source_type, quality, branch_type)` 按 `evolution_more` 外键 `gerTypeID1` 与 `rank == 当前 star` 接受自分支/分支目标，`TK_GerManager::cs_pinkger_branch_up_rank 0x35FD → 0x35FE` 请求 `{u64 gerUID,u16 branchTypeID,u16 foodCount,foodCount×u64 foodUID}`、成功回 `{u8 1,u64 oldUID,u64 newUID}`、失败仅 `{u8 2}`，校验闪光目标 `sub_star!=0`、分支行、不在家园守护/环绕物，复用 `superger_rank` 的 `rewardtype 1` 金币/道具与 `rewardtype 2` 同树食物规则，成功扣齐成本/食物后删旧目标与食物、复制等级/经验/觉醒等字段到新 uid 的新模板 `star+1`，`Repository::SaveRoleReplacingGer` 在 `SaveRole` 同一事务内用新 rowid 迁移 `role_formation`/`role_mirage_team`/`role.medals`/`role.ger_crystals` 并清 `role.equips`，保存失败整份 `Role` 快照回滚，成功 pre-push 新精灵 `0x28EA`+队伍 `0x28AC`(+清装备时 `0x2984`) 后回包并推货币/道具数/旧与食物 `0x28BE`/战力任务），叠加此前 M54 A2 切片 7 灵源装备额外属性（schema v77 新增幂等 `item_soul_attr(role_id,item_id,slot,attr_type,attr_value)` 表 + v76→v77 迁移，解析 `xml/soulequip_book` 76 行 `id/type/bookid` 到 `SoulEquipBookProto` 与 `soul_equip_books_by_type_` 并确认 Type 115..118 灵源装备四类；`Role` 增 `item_soul_attrs` 六槽数组 + dirty，`WriteItemRecord`/`WriteEquipRecord` 对灵源装备输出 `{u8 slot,u8 serverAttr,u32 value}` 词条行；`cs_soulEquip_extra_z_attr 0x60ED → 0x60EE` 请求 `{u64 targetID,u8 src}`、应答 `{u8 src,u64 targetID,u16 count,count×{u8 slot(0),u8 serverAttr,u32 value}}`，`src=1` 校验本人精灵或训练师 1000，`src=2` 走世界排行来源，`EffectiveSoulEquipExtraAttrs` 仅取训练师 1000 的 111..114 槽已装 Type 115..118 物品并按服务端属性 id 求和；未知/非法 src 回显空行，畸形包降级 `{0,0,0}`，只读不推送不写库；`frame.hpp` 显式登记 `0x60ED→0x60EE`），叠加 M54 A2 切片 6 水晶链（schema v76 新增幂等 `ger_crystal(role_id,ger_id,crystal_type,crystal_rank,crystal_level,level_exp,rank_exp)` 表 + v75→v76 迁移，并利用 `GerProto::is_physics`；`cs_crystal_info 0x533A → 0x533B` 请求 `{u64 gerUID}`、成功 `{u8 1,u64 gerUID,u8 physicsFlag(1/2),u16 count,count×{u8 type,u8 rank,u16 level,u64 levelExp,u64 rankExp}}`、失败仅 `{u8 2}`，校验目标主表模板 `star>6` 与角色 `level>=200`、按 11 槽前缀（slot5 物理用 type6/非物理用 type12）校验 `xml/crystal` 的 roleLevle/gerRank 或 pinkrank/gerAwake 解锁门；`cs_crystal_uplevel 0x5335 → 0x5336` 请求 `{u8 type,u64 goldAmount,u64 gerUID}`，按 `PM_CrystalManager::getCurrentRankPerLevelUpExp` 公式 `d=level*20/maxLevel+5; floor((d*d*(ExpSum/maxLevel)/250)/1000)*1000` 累加 levelExp 跨级，消耗等量金币并封顶本 rank `lmax`；`cs_crystal_uprank 0x5337 → 0x5338` 请求同形，按 `xml/crystal` 当前 rank 的 `RankCost` 消耗物品 32024 源质晶簇并累加 rankExp 跨 rank 至 7，保留 level/levelExp；三条成功均缓存 `ger_crystal` 状态并保存前整份 `Role` 快照回滚，`uplevel` 推货币 `0x277D/0x277F`、`uprank` 推 `PushItemCounts` 道具数量帧，`frame.hpp` 显式登记三条应答 id），叠加 M54 A2 切片 5 小百变怪换体（无 schema 改动，新增 `Catalog::IsSuperGerExchangeTarget(type_id, quality)`：目标主表 `xml/supergeneral` 的 `super_star == 1` 且非 37350；基础目标 `super_ger_rank_bases_` 缺失或自映射时直接允许，分支目标依 `super_ger_rank_trees_` 要求 `source->star > evolution_more` 品质阈值；`cs_ger2_exchange 0x47E7 → 0x47E8` 请求 `{u64 gerUID,u32 targetType}`，成功回 `{u8 status=1}` 失败仅 `{u8 status=2}`，校验源为本人主表 37350 且不在 `role.formation`/`home_cirrus[*].ger_id`/`homeland_monster_uid`，目标 1..0xFFFF、非 37350 且行合法，原地替换 `GerRole::type_id` 并保留 star/level/exp/skin，保存前整份 `Role` 快照回滚失败，成功推 `PushGersNew(session, *role, {index})` 即 `0x28EA` 单行刷新，`frame.hpp` 显式登记 `0x47E7→0x47E8`），叠加 M54 A2 切片 4 闪光升阶（无 schema 改动，Catalog 解析 `xml/superger_rank` 的 270 条非空 `<gerrank gerid rank>` 行到 `GerSuperRankCostProto{rewards}` 并按 `(gerid<<8)|rank` 调用 `FindSuperGerRankCost(gerid,rank)`，同时解析 TSV `xml/ger_evolution/evolution_more` 的两行 `1 37230 37230 6`/`2 37230 37250 6` 到 `super_ger_rank_trees_`/bases 并 `IsSuperGerRankBranchType`/`IsSuperGerRankTreeFood` 判定分支树；`cs_pinkger_up_rank 0x35E9 → 0x35EA` 请求 `{u64 gerUID,u16 foodCount,foodCount×u64 foodUID}`、成功回 `{u8 1,u64 gerUID}` 失败仅 `{u8 2}`，校验目标主表 `FindAnyGer` 为 `sub_star!=0` 的闪光精灵且当前 `star` 有配表行，按 `rewardtype 1` 累加金币（20007）或道具栈（如 32106），按 `rewardtype 2` 累加食物数并逐槽要求 `food->star >= reward.rank`，校验 `foodCount<=64`、食物非 0/自身/重复/主阵/幻影且 `level<601`、非分支树目标须同 `type_id`、分支树目标按 `evolution_more` 双向判定同树且目标品质阈值，金币与道具栈足够后扣金币/消耗道具栈、目标 `star+1`、删食物行、整份 `Role` 快照回滚保存失败，成功推货币、消耗道具数、逐只 `0x28be` 与战力任务；`frame.hpp` 显式登记 `0x35E9→0x35EA`），叠加 M54 A2 切片 3 M18 精灵批量升星（无 schema 改动，Catalog 解析 `xml/ger_rank` 的 star 1..7×quality 0..30 行到 `GerRankCostProto{coin,item_cost}` 并 `FindGerRankCost(star,quality)`，`cs_ger_batch_uprank 0x28FA → 0x28FB` 请求 `{u64 gerUID,u16 materialCount,materialCount×u64 materialUID}`、成功回 `{u8 1,u64 gerUID}` 失败仅 `{u8 2}`，校验目标主表普通模板 `sub_star=0` 且当前品质 <20 非 9/19、`new_quality<=帧十位+9`，每只材料非 0/非目标/不重复/不在主阵、同 gestar 非闪光/神格/幻影且 `sub_star=0`、品质 0 且 `level<=1`，按所跨品质逐步累加 `xml/ger_rank` 的 `coin` 与 `itemcost`（扣 `role.gold` 与 20071 星之砂），快照回滚保存失败，成功更新目标 `star`、删材料行、推货币+道具数量+逐只 `0x28be`+战力任务，`frame.hpp` 显式登记 `0x28FA→0x28FB`），叠加 M54 A2 切片 2 M18 精灵二转换体（无 schema 改动，Catalog 解析 `xml/ger_rank_god` 的 40 条 `<ger id>` 行到 `GerRankGodCostProto{rank_id,items}` 并增 `GerProto.rank_god1/rank_saint1`，`cs_ger_second_transmigration 0x28FC → 0x28FD` 请求 `{u64 gerUID}`、成功仅 `{u8 1}` 失败仅 `{u8 2}`，校验目标主表普通模板且 `sub_star=0`、`star=24` 取 `rankgod1` / `star=29` 取 `ranksaint1`、对应 `ger_rank_god` 行存在、合并同类项后背包数量足够，扣料并 `star+1`、不改金币、整份 `Role` 快照回滚保存失败，成功推 `PushItemCounts` 与战力任务，`frame.hpp` 显式登记 `0x28FC→0x28FD`），叠加 M54 A2 切片 1 M18 精灵二转升星（无 schema 改动，Catalog 解析 `xml/ger_rank_second` 的 7001/7002/7003×8 段（`quility` 20..23→索引 0..3、25..28→4..7，q24 留给二转换体），`GerProto` 增 `spconst`；`cs_ger_second_up_rank 0x28F8 → 0x28F9` 请求 `{u64 gerUID,u16 foodCount,foodCount×u64 foodUID}`、成功回 `{u8 1,u64 gerUID}` 失败仅 `{u8 2}`，校验目标为主表普通模板且 `sub_star=0`、当前 `star` 在 20..23/25..28 有成本、金币≥`coin`、材料数=`gerconstnum`、材料非 0/非目标/不重复/不在主阵、同为同 gestar 非闪光 `sub_star=0` 且品质 0 的普通精灵，扣 `role.gold`+目标 `star+1`+删 `role.gers` 并快照回滚，保存成功推货币、逐只 `0x28be` 与战力任务，`frame.hpp` 显式登记 `0x28F8→0x28F9`），叠加 M41 切片 38 Alpha 神装洗灵（schema v75 新增幂等 `item_alpha_soul(role_id,item_id,alpha_soul_id)` 表 + v74→v75 迁移，解析 `xml/alpha_ger_equip/alphaequip_soul_information` 并按 `type` 1..3/4..6/7..8/9/10 推导 113/107/108/115/116 属性与 600/900/1200、6/9/12 数值，`cs_alphaEquip_spirit 0x4925 → 0x4926` 请求 `{u64 itemUID,u16 materialID}`，成功回 `{u8 1,u64 itemUID,u16 alphaSoulID,u16 attrCount,attrCount×(u16 type,u64 value)}`、失败仅 `{u8 status}`，状态 1 成功/2 非法请求/3 无材料栈/4 保存失败回滚；材料 42001..42012 按 `(id-42001)%4` 映射候选组、`quality=(id-42001)/4+1`，roll 复用 `CombineNextSeed(role,(oldSoul<<32)^(itemID<<16)^materialBefore)%10000`，校验 Type 125..130 神装与 Type 140 材料并快照回滚，`WriteAlphaEquipData` 输出真实 `0x68` 精魄与 `0xa0` 属性，`frame.hpp` 显式登记 `0x4925→0x4926`），叠加 M41 切片 37 Alpha 神装卸下（无 schema 改动，复用 `role.equips`/`item_equip`，`cs_alphaEquip_down_equip_pos 0x4922 → 0x4923` 请求 `{u64 gerUID, u8 pos, u8 mode}`，应答失败仅 `{u8 status}`、成功 `{u8 status, u64 gerUID, u64 itemUID, u8 pos, u8 mode}`，状态 0 成功/1 非法请求或精灵非本人/非 8 星/2 该槽无装备/3 mode 非 1 或保存失败，校验本人 8 星模板精灵并按 `(ger_id,pos)` 删除 `role.equips` 记录并快照回滚；`frame.hpp` 显式登记 `0x4922→0x4923`），叠加 M41 切片 36 Alpha 神装精炼阶位（schema v74 新增幂等 `item_alpha_rank` 表 + v73→v74 迁移，解析 `xml/alpha_ger_equip/alphaequip_rankrate` 与 `scroll_rate`，`cs_alphaEquip_alphaRank 0x491E → 0x491F` 请求 `{u64 itemUID}` 应答 `{u64 itemUID, u16 nextAttrCount+attrs, u32 materialID=32185, u16 cost}`（满阶为 0），`cs_alphaEquip_alphaRankUp 0x4920 → 0x4921` 请求 `{u64 itemUID, u16 selectedCount, selectedCount×{u32 itemID, u16 count}}` 应答 `{u8 status, u64 itemUID}`、成功追加 `{u16 newRank, u16 attrCount+attrs}`，状态 1 成功/2 roll 失败已扣料/3 非法请求或选材（至多 4 卷轴、总率 ≤9999）/4 缺材料/5 保存失败回滚，按 `CombineNextSeed(role, (rank<<32)^(item_id<<16)^base_before) % 10000` 与成功率判定，`WriteAlphaEquipData` 输出真实 rank 与 `floor(template_attr*rank/10)` 派生属性，`PushItemCounts(pre_push=true)`），叠加 M41 Alpha 神装芯片强化（切片 35，无 schema 改动，`cs_alphaEquip_reinforce_diamond 0x491B → 0x491C` 请求 `{u64 diamondUID}`，应答失败 `{u8 status,u64 diamondUID}`、成功再附 `{u16 newLevel, u16 oldAttrCount+旧属性列表, u16 newAttrCount+新属性列表}`，状态 0 成功/1 非法或非芯片/2 已满 10 级/3 材料不足/4 保存失败，校验 Type 131..136、按 `quality_id*10*level` 扣 21225 并 `PushItemCounts` 预推、快照回滚，`frame.hpp` 显式登记 `0x491B→0x491C`），叠加 M41 Alpha 神装芯片强化消耗（切片 34，无 schema 改动，`cs_alphaEquip_diamond_reinforce_cost 0x4917 → 0x491a` 无参应答 `{u32 materialItemID=21225, u16 qualityCount=5, 5×{u8 star, u16 levelCount=9, 9×{u8 level 1..9, u32 cost}}}`，解析 `xml/item/diamond_quality` 的五档 `1→2/2→3/3→4/4→5/5→7` 并以 `quality_id*10*level` 生成确定性成本，只读不写库，`frame.hpp` 显式登记 `0x4917→0x491a`），叠加 M41 Alpha 神装上装（切片 33，无 schema 改动，`cs_alphaEquip_up_equip 0x4915 → 0x4916` 请求 `{u64 gerUID, u8 pos, u64 itemUID, u8 mode}` 应答固定五字段 `{u8 status, u64 gerUID, u8 pos, u64 itemUID, u8 mode}`，状态 0 成功/1 非法请求或精灵/2 物品缺失/3 类型不支持（仅 125..130、139、142）/4 非 8 星模板精灵或槽位不匹配（125..130 精确槽 0x27..0x2c、139 槽 0x30..0x32、142 槽 0x36..0x41）/5 mode 2 或保存失败回滚/6 槽位未开启保留，复用 `role.equips` + `item_equip` 删除同槽占用与旧记录并快照回滚，`frame.hpp` 显式登记 `0x4915→0x4916`），叠加 M41 Alpha 神装镶嵌芯片（切片 32，schema v73 新增幂等 `item_alpha_diamond(role_id, equip_item_id, slot, diamond_item_id)` 表 + v72→v73 迁移，解析 `xml/diamond_choose` 六条 `125→131/128→132/126→133/127→134/129→135/130→136` 映射，`cs_alphaEquip_inlay_diamond 0x4913 → 0x4914` 请求 `{u64 equipUID, u8 slot, u64 diamondUID}` 应答 `{u8 status, u64 equipUID, u8 slot, u64 diamondUID, u64 oldDiamondUID, u64 oldEquipUID}`，状态 0 成功/1 非法装备或槽位 `0x2d..0x2f`/2 非法芯片或类型不匹配/3 保存失败回滚，`Role::item_alpha_diamonds` 锁定一芯一槽并 `SaveRole` 全表重写，`0x4910` 输出真实芯片行且已镶芯片继承装备 gerID/pos），叠加 M41 Alpha 神装背包列表（切片 31，无 schema 改动，解析 `xml/item/item` 的 `<Attribute>` 到 `ItemProto::attributes`，`cs_alphaEquip_bagList 0x490D → 0x4910` 无参仅筛 Type 125..136 回 `{u16 count, count×(u64 itemID + ReadFromAlphaEquipSteam 体)}`，体含 `u16 itemID,u16 level,u64 exp,u8 rank,u64 gerID,u8 pos,u64 worldRankGerID,u8 worldRankPos,u16 baseAttrCount+((u16 attr,u64 value)×N)、u16 diamondCount、u16 alphaRank、u16 alphaRankAttrCount、u16 alphaSoulID、u16 soulAttrCount、u16 miniNature,u16 miniLevel,u64 miniExp`，模板属性取 `<Attribute>`，装备归属取 `role.equips`，芯片取 `item_alpha_diamond`，alpha 阶位/魂/迷你尾暂空；`frame.hpp` 显式登记 +3 应答 0x4910，只读不写库），叠加 M41 Alpha 精灵巨化经验（切片 30，schema v72 给 `ger` 表新增 `enormous_exp/enormous_level/enormous_skin`，`cs_alphaGer_up_enormous_exp 0x48C7 → 0x48C8` 请求 `{u64 gerUID,u16 materialTID,u16 count}`，读 `xml/alphager_enormous/enormous_exp`（1..150 级）与 `enormous_materials`，状态 0 成功/1 非本人 Alpha/2 配置缺失/3 已满级/4 材料类型不匹配/5 库存不足/6 保存失败回滚；成功按 `min(maxExp, oldExp + material.exp*count)` 封顶 20232050 并换算等级，扣材料、写三列 `SaveRole`，pre-push `0x48B0` Alpha 更新与 `PushItemCounts`，`frame.hpp` 显式登记 `0x48c7→0x48c8`；v71→v72 用 `PRAGMA table_info(ger)` 条件 ADD COLUMN），叠加 M41 Alpha 精灵编队/属性（切片 28，无 schema 改动，新增 `cs_alphaGer_bagList 0x48A9 → 0x48AB` 无参回 `{u16 count, count×copyAlphaData 行}` 仅输出 `star==8` 的 38010 等（`u64 gerUID,u16 typeID,u16 quality,u16 level,u64 fightPower 高位0,u64 fightPower,u64 exp,u32 skinID,u16 attrCount,(u16 attrId,u64 value)×N,u16 breakLevel,u16 extraCount,u64 enormousExp,u32 enormousLevel,u8 enormousSkin`，属性 101 攻击/102 生命来自 `MakePlayerActor`，`fightPower=attack*2+hp` 近似；`cs_alphaGer_attr 0x48AD → 0x48AE` 回显 `{u64 gerUID,u8 mode}` 且仅本人 8 星且 mode 1/2 回 101/102 否则 0 行；`cs_alphaGer_up_fight 0x48B1 → 0x48B2` 请求 `{u64 gerUID,u8 pos,u8 mode=1}` 校验 8 星/槽位上限并复用 `Role::formation` `SetFormationSlot` + `SaveRole` 失败回滚、回 `{u8 status(0/1/2/3),u64,u8 pos,u8 mode}`；`cs_alphaGer_down_fight 0x48B3 → 0x48B4` 按 `FormationGerAt` 清槽并 `SaveRole` 失败回滚、回 `{u8 status(0/1/2/3),u64,u8 mode}`；`frame.hpp ResponseCommandFor` 显式登记四条含 0x48a9 +2 异常），叠加 M41 阵型装备洗炼（schema v71 `item_formation_attr`/`item_formation_refine`，`cs_formationequip_refine_attr 0x46B7` 无 pending 回 `{1,u64,0,0}`、pending 时回放 `choices`+旧槽，`cs_formationequip_refine 0x46B9` 请求 `{u64 itemUID,u8 slot,u8 count(1|10)}` 读 `commonconfig formationequip_refine_costid=20325 × costnum=5` 扣 5/50 颗、按 `xml/formation/formation_slot` + `formation_poor` 池范围 roll 1/10 条 `{u8 idx,u8 serverAttr,u32 value}` 存 `item_formation_refine` 并 pre-push 0x2976，`cs_formationequip_confirm_attr 0x46BA` choice 0 清 pending、1..N 写 `item_formation_attr` 对应槽并 pre-push 0x2984，状态 1/2/3/4/5 与 confirm 1/2/3；Type-106 阵型宝石槽位数 = Star，在 `WriteItemRecord`/`WriteEquipRecord` 输出 Star 条 `(slot,attrType,value)`，无覆盖槽按 itemID/SType/Star/slot 从池范围确定性取值），叠加 M41 Z 纯晶升阶/精炼（schema v70 `item_z_attr`/`item_z_refine`，`cs_zequip_refine_attr 0x29C2` 无 pending 回 `{0,u64,0,0}`、pending 时回放 `choices`+旧槽，`cs_zequip_refine 0x29C4` 请求 `{u64 itemUID,u8 slot,u8 count(1|10)}` 读 `commonconfig zequip_refine_costid=20134 × costnum=5` 扣 5/50 颗、roll 1/10 条 `{u8 idx,u8 serverAttr,u32 value}` 存 `item_z_refine` 并 pre-push 0x2976，`cs_zequip_confirm_attr 0x29C5` choice 0 清 pending、1..N 写 `item_z_attr` 对应槽并 pre-push 0x2984，状态 0/1/2；`cs_zequip_advance 0x29C0` 请求 `{u64 itemUID,u16 count,count×u64 costUID,u64 gerID}` 读 `xml/zequip_ger_upgrade` 17401→17501 等同款 `need_num1=5`+`need_id2=20007` 金币，需 1 目标+5 材料共 6 份，消耗并发放 `aim_num`，迁移 `item_equip` 与精炼槽覆盖，状态 0/1/2/3/4/5/6；Type-95 纯晶按 Type-94/105 拆份行并在 `WriteItemRecord`/`WriteEquipRecord` 输出 4 槽 `(slot,attrType,value)`，无覆盖槽走 itemID/star/slot 确定性默认值），叠加 M41 日常奖励面板（schema v69 `role.daily_reward_claimed_day/daily_reward_generic_id/daily_reward_title_mask`，`cs_daily_get_list 0x2AF9 → 0x2AFA` 返回两条 `{u8 type,u8 value,u8 isGet}`：type1 = `xml/item/reward_title` 当前称号行 0，type2 = `xml/item/reward_daily` 当日/下一条行号（1..30 首月，31..90 五行循环，30→31、90→31）；`cs_daily_draw 0x2AFD → 0x2AFE` 请求 `{u8 type}`，成功回 `{u8 1,u8 type,u8 value,u8 1}`，失败单字节 status（2 非法/3 已领/4 缺配表/5 保存失败），type1 发徽章 100 并置 title 位图，type2 发当日 2–3 条物品/货币/精灵并更新 day+generic，每日本地日一次；精灵复用 `FindAnyGer` 并推 0x28EA+图鉴刷新，修改前快照背包/精灵/货币/每日字段回滚，成功 pre-push 道具/货币/精灵帧再回包），叠加 M41 专属装备标记/升级（无 schema 改动，`cs_exclue_equip_flag 0x27A0 → 0x27A1` 无参回 `{u8 flag}`（角色拥有已升级 Type 101..104 专属装备时 1，否则 0，只读不写库）；`cs_exclue_equip_levelup 0x2985 → 0x2986` 请求 `{u64 itemUID,u32 costID,u16 count}`，应答 `{u8 status}`（0 成功/1 非法/2 非专属装备/3 能量源石不足/4 满级/5 保存失败），解析 `xml/ger_exclusive/equip_exp`（star4..7、1..100 级 `max_exp/acc_exp`）与 `xml/commonconfig` `excluisve_item_id=34100`/`excluisve_item_exp=10`，按 count 扣 34100 并累加经验跨级/满级封顶，写 `item_level`/`item_exp`，快照回滚失败，成功 pre-push 0x2984+0x296D 再回 0x2986），叠加 M41 飞机装备加载（无 schema 改动，`cs_plane_item_equip 0x5B09 → 0x5B0A`，空请求，`TK_SceneLoading::initDataOnFrame` 在 `cs_item_equip` 后调用；`ItemManager::onServerMsgRecv` 把 `0x5B0A` 走 `sc_item_equip`，应答 `{u16 count, count×EquipRecord}`，从 `role.karos.plane_equip` 过滤模板/背包有效行，`uid/item_id=item_id`、`ger_id=0`、`pos=slot`，只读不写库，`WriteEquipRecord` 补齐等级/rank/附魔/legend/升星/exp），叠加 M41 技能宝石批量合成（无 schema 改动，`cs_diamond_batch_combine 0x5471 → 0x5472`，请求 `{u16 count,count×u64 itemUID}`，应答单字节 `{u8 status}`（1 批量成功/2 无目标宝石/3 宝石不足/4 异常/5 金币不足/8 部分成功），沿 `xml/item/skillstone` 的 `PreID` 找根再按 `NextID` 级联做 3 合 1，按目标行 coin 从 `role.gold` 尽量支付，金币截断时停在该级回 8，请求仅统计传入 uid，净差值改背包并成功推 `PushCurrency` + `PushBagRefresh`，`SaveRole` 失败快照回滚），叠加 M41 技能宝石合成（无 schema 改动，`cs_diamond_combine 0x5462 → 0x5463`，请求 `{u16 materialTypeID,u16 count}`，应答单字节 `{u8 status}`（1 成功/2 无对应目标宝石/3 技能宝石不足/4 异常/5 金币不足），解析 `xml/item/skillstone` 的 `id/NextID/PreID/coin`，每 3×count 原材料合成 count 个 `NextID` 并扣 `目标coin×count` 金币，成功推 `PushCurrency` + `PushBagRefresh` 并落库，失败快照回滚），叠加 M41 装备兑换（无 schema 改动，`cs_item_x_get 0x29A2 → 0x29A3`，请求 `{u16 targetID,u16 count,count×u64 costUID}`，应答 `{u8 status}`（1 成功/2 目标不存在/3 消耗品不存在/4 消耗品不足或货币点券不足/5 类型不符/6 消耗品已升品），mode 5 键石 7010..7080 步长10 消耗其它键石+500 钻石，mode 6/7/9 分别四件同星 rank0 非粉装未装备 Type1/2/3/33..36 且非反向传奇前体换 10719..10724 / 10725..10730 / 10750..10755，mode 8 四件 Type47..55+100 点券换 15813..15818 / 6061..6063，整栈消耗并快照回滚、成功推货币/点券与背包刷新并落库），叠加 M41 一键换装（无 schema 改动，`cs_item_auto_up_equip 0x2990 → 0x2991`，请求 `{u64 gerUID,u8 mode}`，应答 `{u8 status}`（0 成功/1 参数或保存失败/2 无候选/3 无可换），解析 `xml/item/item` 的 `SType` 到 `ItemProto::sub_type`，按 `DAT_0249b080/b040/b0b0/cbc0/cba0` 槽表与 `equiptype` 解锁等级逐槽挑选最高 `(Star,SubStar,rank,level,UID)`，符文/精华/训练师宝石/Z 纯晶按颜色/类型族互斥，成功后改 `role.equips` + `equips_dirty` + `SaveRole` 失败回滚并 `PushBagRefresh`），叠加 M41 装备退化（无 schema 改动，`cs_item_down_rank 0x29A4 → 0x29A5`，请求 `{u64 itemUID,u64 itemGerID}`，成功回 `{u8 1,u16 1,奖励行(道具6=boxID<<16|1),u64 itemUID,u8 newRank}` 并 `PushBagRefresh`，状态 2 装备品阶为0 / 3 没有这个装备 / 4 消耗品不足(入库或保存失败) / 5 道具类型不符合，扣 1 级并返还 `10+Star` 装备箱，`item_rank` 到 0 删行），叠加 M41 宝物精炼（无 schema 改动，`cs_item_eat 0x2989 → 0x298A`，请求 `{u64 itemUID,u64 itemGerID,u16 count,count×u64 materialUID}`，按 `xml/item/treasure_exp` 累计阈值（Star5 走 exp5 列）计算 rank 0..9，每材料贡献 `material.exp + 10`，整堆消耗材料，状态 1..5，`ItemData+0x2c/+0x5c` 输出与 `item_rank`/`item_exp` 持久化），叠加 M41 符石吞噬（无 schema 改动，`cs_stone_eat 0x2992 → 0x2993`，请求 `{u64 itemUID,u64 itemGerID,u16 count,count×u64 materialUID}`，按材料 exp+baseExp(star,type)×(rank+1) 累加并按目标 `stone_exp`/`stone_essence_exp` 重算 level（10 级封顶），状态 1..8，`ItemData+0x5c/+0x2a` 输出与 `item_level`/`item_exp` 持久化），叠加 M41 粉色装备升品（schema v68 `item_rank_over_tim`，`cs_item_up_rank_pink 0x29B6 → 0x29B7`，6 张 `*_rank_level` 累计阈值表与 4 张材料经验表、`bg_speed_equip.rankrate` 缩放、`total=原 exp+count*exp` 跨级/满级封顶、状态 1..6、`ItemData+0x4c` rankOverTim 输出/持久化，并修正 SubStar=2 初始 rank=0），叠加 M41 符文传奇锻造（无 schema 改动，`cs_item_stone_legend 0x29B2 → 0x29B3`，解析 `xml/legendary` typeID 3/4 消耗 32066/32067×200 与 `xml/item/item` 神符文/神精华 73..80 映射，主符文需 Star=7 且 rank≥10，41..44→73..76（5063..5066）、57..60→77..80（5059..5062），状态 1..6，旧 uid→新 uid 的背包/装备/state 全表重键与预推 0x2975/刷新），叠加 M41 符文精炼升品（schema v67 `item_exp`，`cs_item_stone_uprank 0x29A8 → 0x29A9`，解析 `xml/item/stone_level_consume` 两段累计金币表与 `stone_exp`/`stone_essence_exp` 等级表，主/材料同 Type+Star、新 rank=`min(RankMax, 主rank+材料rank+1)`、金币=新 rank 累计值−主/材料累计值、exp 相加并按表重算 level，状态 1..8，`ItemData+0x5c` 输出与持久化），叠加 M41 神赐锻造（无 schema 改动，`cs_item_god_forge 0x29B8 → 0x29B9`，解析 `xml/item/transformpink`、`xml/blackgold_forge`、`xml/pink_trainer_pink` 三表，源 `RankMax`/超凡 100/训练师 10 精炼门槛 + 传奇形态 legend 5 门槛，材料 32100/32159×5/32150×2，状态 1..5，旧 id → 新 id 的背包/装备/state 重键与刷新，`item_rank` 持久化上限放宽到 100），叠加 M41 传奇锻造进阶（schema v66 `item_legend`，`cs_legend_uprank 0x29B0 → 0x29B1`，`rank_item_perfect` legendary=101..105/needrank=11..15、costtype 1/2/5 材料组、legendLevel 0..5、状态 0..6、`ItemData+0x62` 输出与持久化），叠加 M41 完美精炼（无 schema 改动，`cs_item_pft_uprank 0x29A6 → 0x29A7`，解析 `xml/item/rank_item_perfect` 5 阶段，rank 10..15，金币/20044 进阶石/副本或传奇前体材料、状态 1..8），叠加 M41 传奇装备锻造（无 schema 改动，`cs_item_make_legend 0x29AE → 0x29AF`，解析 `xml/legendary` 与 `xml/description/legendary_item`，rank≥10 粉装前体 + costtype 1/2/5 材料、状态 1..6、背包/`item_rank`/`item_equip` 重键与刷新），叠加 M41 装备升品（schema v65 `item_rank`，`cs_item_up_rank 0x2981 → 0x2982`，`item_rank`/`trainer_item_rank`/`accelerate_rank` 表解析、金币/徽章费用、材料同 Type/Star（训练师另同 Name）、rank 0..10 上限、状态 1..10、`ItemData+0x2c` 输出与持久化），叠加 M41 粉色装备升星（schema v64 `item_up_star`，`cs_item_up_star 0x5B0F → 0x5B10`，`pink_equip_starup_idmap`/`pink_equip_starup` 表解析、20425 极光星尘 135/165/… 消耗、1..35 级上限、状态 0/4、`ItemData+0x64` 输出与持久化），叠加 M41 装备附魔（schema v63 `item_enchant`，`cs_item_enchant 0x299F → 0x29A0`，键石 7010/7030/7020/7070/7040/7080/7060/7050 映射、1..20 级金币/徽章/键石消耗、覆盖重置 1 级、状态 2..7、`ItemData+0x60/+0x61` 输出与持久化），叠加 M41 装备强化/一键强化/精灵一键强化（schema v62 `item_level`，`cs_item_reinforce 0x297C → 0x297D`、`cs_item_max_reinforce 0x297E → 0x297F`、`cs_item_auto_max_reinforce_for_ger 0x29AB → 0x29AD`，普通/宝石/训练师装备三套消耗与金币/徽章扣费、等级上限、逐级新等级列表与持久化）；M16 日常条件 900/902（Karos/Dragon 报名成功写 `role_daily` key 29/30 并推 `0x4E8C`）；M53 家园首领主动循环（schema v61 `role_homeboss`，`cs_homeboss_info/self/attack/buy_times/get_reward` 0x3D55..0x3D60、日常条件 601、领奖推 `0x3D56`）；M52 日常任务条件 3009/600（复用 `role_daily` key 6/27）；M51 背包/精灵出售（`cs_item_sell 0x296F` / `cs_ger_sell 0x28AE`）；M50 资质 attr_addition 接入玩家侧战斗/快照/战力；此前 M49c 训练师专精配表元数据与按专精选初始精灵 `ce5149e`、M13 13.7 PVP 前八战报/回放 `7b90c1b`、§8.32 补充取证 `13d150b`、M49b 训练师战斗技能特殊效果 `2cce1e1`、M49a 训练师战斗技能基础属性 `c33957d`、M48 训练师职业/战斗技能 `f08813e`、M47 幻影队伍协议/持久化 `a4d714c`、M46i 训练师专精 `1a32d2f`、PVP 免费挑战与全重置协议 `882a01d`；更早文档同步与清理见 `398eec6`、`3c1597a`
- M46a 调研/分类工具已提交 `7b4b7cf`；M46b-0/1/2 已落地 6v6 模拟与回放编码、
  技能元数据生成表、首批效果执行器及队伍战斗技能/被动调度（初始/上限能量、
  必杀后回能/抽能、百分比/固定值攻击/生命/伤害/减伤光环、反伤、复活、时机触发
  的追击/必杀前控制/驱散/死亡印记、必杀后增益与减伤、开场/敌方领域光环与自身
  减伤、回合开始驱散、出手前攻击翻倍、受击反击、伤害回避/反制眩晕、多充能
  可恢复护盾、开场/必杀后/复活后无敌窗口、限时团队减伤、死亡触发持续治疗、
  治疗减益与必杀回血、沉默、低血量条件倍率与必杀伤害系数、触发时机族
  on_damaged/on_crit/on_dodge/round_end；见
  `M46_BATTLE_SKILL_RESEARCH.md` §8），现有 1v1 行为
  未改。M46b-3 已落地真实布阵槽位（`cs_ger_standup` / `cs_ger_move_pos` /
  `cs_ger_unload`，schema v53 `role_formation`）并把副本/世界 Boss/道馆/竞技场/
  真实 PvP/回放/魔藤/膜拜/飞机矿/龙穴共 10 个 world 战斗入口接入 6v6；
  M46b-4 真机回归通过后已切为默认开启（`PKQ_TEAM_BATTLE=0` 可显式回退旧 1v1 writer，
  仅双方总单位数 >2 时走 6v6）；`vertical_slice.py` 已隔离日签随机 20001 依赖，
  独立端口切片全绿。
- M46b-4 已完成真机 6v6 Frida 回归（6 己方 + 6 敌方、win1/win0、12 fighters /
  27 actions、hurt delta/治疗/buff 层数/死亡分支/结算排名）：发现
  `structDatas` 头插动作链表导致客户端倒序播放，已在 `WriteTeamReplay` 反向写
  actions 并加 self-test 锁定；证据见 `M46_BATTLE_SKILL_RESEARCH.md` §8.23 与
  `server/artifacts/M46/`（不提交）。测试首只上阵精灵须用 starter id 以避开客户端
  缺失 spine 的 fallback（见 §8.23）。
- M46c-15 已完成 38013 究极星核（满血复活 + 70% 减伤 + 1 回合后净化
  进化）与 38075 鬼影仆役/鬼泣炸弹（死亡时 400% × 仆役数量 AOE）/
  2 回合诅咒（只普攻己方队友）；诅咒未接管主动技能、5% 无视无敌仍待办。
- M46c-14 已完成 38073-75 炼炎空间主体：攻击后 15 次决斗、35% 必暴追击、
  秒杀概率 1%/10 次累积、胜利 ×3 伤害叠加与连斗、决斗后恢复 HP/怒气、
  追击次数倍 AOE、2 回合鬼影 +100% 承伤与死亡清除；鬼影仆役/鬼泣炸弹/
  诅咒与 5% 无视无敌登记待办。
- M46c-13 已完成 38014/38015 究极之月/日：开场自身+2 队友 1 血保护，
  第 2 回合起月日交替并治疗受祝福队友 5% 最大生命；日形态普攻召唤 10 倍
  太阳伤害并叠神日标记（最多 20 层，回合前 8 倍/层结算，受击给攻击者 +2），
  月形态消耗标记永久降抗 8%/层。
- M46c-12 已完成克隆 I/II~VI：17337/27337 入场随机复制敌方外观与主动技能，
  升级件 17333~17336/17338（及闪光系）决定复制进阶等级 5~30；超级精灵排除
  因 catalog 无标记暂未实现。
- M46c-11 已完成生命链接剩余传导路径：回合末 DoT、回合前标记伤害、
  主动技能/普攻反射、27235 受击反射均触发同源链接传导（不递归）。
- M46c-10 已完成 37259 月之誓约：第 1 回合满月、之后每回合开始切换；
  满月禁止行动并随机保护 1 名队友（除自身，致死留 1 血），新月清空保护且
  技能/普攻目标变为敌方全体。
- M46c-9 已完成决斗剩余强化：37137/47137 决斗濒死强制留 1 血并免疫后续 3 次
  伤害（复活刷新），37140 胜利后攻击力翻倍可叠加，47139 胜利后伤害 ×2.5 可叠加，
  37142/47139 胜利后立即连斗下一个存活敌人；37136/37137/47136/47137 不再
  安装通用复活。
- M46c-8 已完成月亮守护/免控与旭日灼烧：37257 自身免控+致死留 1 血，
  47255 额外自身速度+350 并守护任意 2 名队友，控制与鬼影标记对免控目标失效；
  47238 令太阳命中叠加永久不可驱散灼烧（上限 25 层，每回合
  `来源攻击 × 400% × 层数`），43026 等驱散无法移除。
- M46c-7 已完成决斗基础与追打/必暴击：37132/47134 在自身回合随机选 1 个存活
  敌人进行双方各 15 次无特效普攻（替代本回合技能/普攻），37134（10%）/47136
  （35%+必暴击）追加 1 次攻击，37135 暴击 +30%，37138 决斗必暴击。
- M46c-6 已完成生命链接：15034/17254/27254/27146 必杀命中形成共享链接
  （50%/70%/100%），17256 额外 +1 目标、27256 目标变为全体，17255/27255 让
  被链接单位承伤 +50%/+100%；直接命中另一个链接目标时承受额外 share 伤害
  （已接入技能/普攻/代伤/太阳路径，DoT/反击/反射路径待补）。
- M46c-5 已完成太阳召唤：37237 基础太阳（每次出手后随机目标 3 倍攻击）、
  37238 提升到 5 倍、37240/37241 攻击次数 +1/+2（37241 替换 37240）、
  47235 超级召唤（2 太阳 × 2 次 5 倍攻击）；技能/普攻/蓄力起手均触发，
  眩晕/修复/查克拉不足跳过时不触发，日志 action_id=51。
- M46c-4 已完成闪避几率与暗影诅咒代伤：37176/37178/47175 提供百分比闪避
  （20%/30%/55%，上限 100%）；任意闪避成功后，37177/47175 让场上第一个存活鬼影
  目标代替闪避者承受该次最终伤害的 2 倍（主动技能与普攻路径均接入，日志
  action_id=51，无鬼影目标时普通闪避）。
- M46c-3 已完成 on_death 专属形态：47193 两段死亡（破损躯体 → 1 回合免伤禁手修复，
  无队友则失败）、38085 死亡进入修复并立即对至多 3 目标造成 5 倍攻击伤害、
  37236/47234 星核（1 回合内被毁永久死亡，存活则进化满血满怒并驱散负面）；
  `revive_blocked` 可阻止专属形态。
- M46c-2 已完成查克拉资源与鬼影标记：编排解析 `chakra_max/cost_attack/cost_damaged`
  （37213/37217/37220/37223/47215），攻击消耗+倍率、受击消耗+减免、耗尽禁攻；
  37173 攻击后施加 2 回合鬼影（37174 必中、37175/47174 提到 50%/75%），鬼影拥有者
  免疫、全场最多 2 个、来源死亡清除；同时修复完全减伤时技能误回退普攻的问题。
- M46c-1 已完成层数式标记/DoT 与蓄力天照：38064 凤炎 5 层标记（每层 -5% 速度、
  出手前 260% 攻击/层伤害、已标记目标 380% 伤害）、43027 必杀后 30% 概率 3 回合
  10% 最大生命 DoT、37202/47199 蓄力 1 回合后 20 段 50% 攻击（无视无敌/减伤）、
  目标能量上限 25% 永久灼烧与禁复活；解析器新增 `charge` 标签与 `charge_turns`。
- M46b-2e 已完成触发时机族：on_damaged（27235 反弹链接）、on_crit（17204 最小
  暴击模型：基础暴击率为 0，仅按被动明示概率判定、不虚构暴击倍率）、on_dodge
  （43029 复用 damage_negate 判定蓄能双倍）、round_end（37122/47118 电场均衡，
  顺序 DoT → HoT → 护盾充能 → buff 递减 → round_end 被动）。
- M46d 已完成 awakeSkill / roletalent / medal_skill 元数据整合（§8.25）：
  生成表追加 191 条 awake、4,920 条 talent point、30 条 medal 行；`Catalog`
  与 `SkillCatalog` 按独立命名空间查询（awake 1101..1106 不覆盖主表，
  talent point 支持 u32 id，medal 映射主表 43001..43030 且保留
  damage_type 冲突审计值）；`BattleActor` 增加默认空的 awake/medal 被动槽，
  现有 seeded 1v1/6v6 行为不变；无 schema 迁移。
- M46e 已完成奖章组合（medal_combination 灵能阵，7 条）与奖章技能（43001..43030）
  战斗接入（§8.26）：`medal_combination` 解析进 `Catalog`/`SkillCatalog` 独立命名空间，
  `BattleActor::medal_combination_ids` 在开场由 `ApplyMedalCombinations` 施加团队
  破甲/攻击/护甲、减伤 10%、增伤 5%、20% 血量盾与 3 回合连击 buff；`medal_skill_ids`
  补齐 43003/07/11 必杀后破防、43010/14/18/28 必杀后随机队友护盾/减伤、
  43012/16/20 血量斩杀、43015/19 必杀后 3/5 连击、43021 团队打断、43022 复活
  50% 怒气、43023 禁复活+击杀后自伤 -50%、43030 死亡后全队 HOT 10%×3；
  现有 1v1/6v6 默认空槽行为不变，无 schema 迁移。
- M46f 已完成 awakeSkill 运行时第一阶段（§8.27）：191 条觉醒技能按 19 种字段形状
  全部接入战斗（flat 攻击/生命/法穿/破甲/护甲/法抗/暴击、团队攻击/生命光环、
  普攻/必杀伤害系数、必杀后控制/爆炸/回血/追加普攻/暴击流血/减伤），
  `ApplyAwakeStartup` 在开场应用 stat/aura/crit 被动；`BattleStats` 增加
  `magic_resist`/`magic_pen`/`crit`，`BattleBuff` 增加对应 flat 字段；
  `awake_skill_ids` 默认空时既有 1v1/6v6 行为不变。
- M46f 第二阶段已完成（§8.28，schema v54）：解析 `awakeunlock`（常规/mega/超级
  三档）、`AwakeConsume` 与 `ResetAwakeConsume`；`ger` 新增
  `awake_skills`/`awake_resets` 文本列并读写快照 awake 行；
  `cs_awake_ger 0x5079`（消耗同名精灵 + 金币/觉醒石）、
  `cs_awake_recast_ger 0x507B`（按槽位与数量扣重置石并随机候选）、
  `cs_awake_exchange_skill 0x507D`、`cs_awake_cancel_skill 0x5080` 全部落地；
  `persistence_check` phase 78 与 `vertical_slice` 觉醒切片覆盖 SIGKILL 持久化。
- M46g 已完成奖章协议与持久化（§8.29，schema v55）：`Catalog` 解析
  `medal_handbook_list` 90 行与 `xml/mirgeneral` 62 个幻影精灵；11 个
  `cs_medal_*` handler 落地（info/handbook/get_list/get/psionics/active/wear/
  trans/up/break/destroy）；`medal`/`medal_state`/`medal_task` 三表保存实例、
  图鉴已见与任务领取；`AttachMedalLoadout` 在 `MakePlayerTeam` 挂载已穿戴奖章
  技能与激活组合，默认空奖章战斗 actor/随机序列不变；phase 79 与奖章切片覆盖
  SIGKILL 与 v54→v55 迁移。
- M46h 已完成 `zskill_des` / `zequip` 元数据独立接入（§8.30，无 schema/协议改动）：
  审计 96 行 / 24 个主表缺失 Z/闪光技能 id 与 `zequip` 96 条钥石来源映射；
  `Catalog`/`SkillCatalog` 新增 `kZSkill` 命名空间、`FindZSkill(skill_id, level)` /
  `FindZSkillByRow` / `FindZEquip`；4 个占位技能（27260/27270/27350/27360）
  标为 `special/placeholder`，保留 27350 1 级重复行 29 与 27360 缺 1 级原始异常；
  `skill_coverage.py` 生成 `kGeneratedZSkillEffects[96]` 与
  `kGeneratedZEquipItems[96]`，现有战斗/协议行为不变。
- M46i 已完成 roletalent 天赋树（§8.31，schema v57）：`Catalog` 容错解析 39 棵
  天赋树 / 4,920 个 point 行，`skill_coverage.py --cpp` 补齐 `flat_value`；
  新增 `role_talent` / `role_talent_meta` 两表与 `cs_talent_get_info 0x3909`、
  `cs_talent_study 0x390C`、`cs_talent_undo 0x390E`、`cs_talent_cooldown 0x3910`、
  `cs_role_buy_energy 0x2779` type 7；`0x2799` restPoint 推送与 `role_info` 字段 44；
  `AttachTalentLoadout` 只挂每树 frontier 行并按 `ApplyTalentPassives` 应用
  无条件 flat/percent 属性，空天赋零影响；`ApplyTalentBattlePassives` 已接入
  前后排/存活条件/每回合天赋及入场减益，`tenacity_bp`/`stun_resist_bp` 已接入
  控制概率判定（沉默只受韧性影响）。111000–114000 训练师专精模型已接入：
  `role_trainer` 持久化 `PM_TrainerData` 的 `trainer_id/special_id`（0 或 1001..1004），
  `0x3B61/63/65` 协议补齐；`BattleActor` 携带 `enchant_type`/`trainer_special_id`，
  四棵友谊树按同系全额/异系折半给暴击、攻击%、生命%、韧性，空专精不生效且不引入
  额外 RNG 消耗。71000 目标低血量
  动态破甲/法穿已接入：`DamageFromRoll` 按 `SkillDef::damage_type` 消费
  `armor_break`/`magic_pen`，零穿透路径与 RNG 顺序保持不变（无 schema 改动）。
- M47 已完成幻影队伍（schema v58）：`role_mirage_team` 7 槽模型与
  `cs_mirage_gerlist 0x4DBD` / `cs_mirage_standup 0x4DC1` / `cs_mirage_unload 0x4DC3` /
  `cs_mirage_move_pos 0x4DC5`；修复 `xml/mirgeneral` 无 `</general>` 导致只加载
  50000 的解析缺陷，62 个幻影模板全部可用；详见 `M47_TEAM_SHADOW.md`。
- M48 已完成训练师职业修为与战斗训练师技能面板（schema v59）：`Catalog` 新增
  `xml/item/trainer_career`（2 职业 × 5 级任务条件/消耗）、`xml/item/battle_trainer`
  （6 技能解锁与 20035 升级曲线）、`xml/item/battle_trainer_attr`（每职业等级
  `lvmax` 与属性值）；五个 handler 真实化：`cs_trainerprof_info 0x40D9`、
  `cs_trainerprof_uplevel 0x40DC`、`cs_trainerProf_battle_info 0x410B`、
  `cs_trainerProf_battle_unlock 0x4110`、`cs_trainerProf_battle_uplevel 0x410E`；
  `role_trainer_prof` 幂等迁移 v58→v59；详见 `M48_TRAINER_PROF.md`。
- M49a 已完成训练师战斗技能基础属性接入（无 schema 改动）：`MakePlayerActor`
  在 `MakeActor` 后按战斗职业等级（career 1）与技能 1/2 等级应用
  `battle_trainer_attr` 的 type 1/2 数值：攻击/生命 `value1` 固定值 +
  `value2` 百分比（先百分比后固定值），type 1 `value3/4` 写入破甲/法穿、
  type 2 `value3/4` 写入护甲/法抗永久 buff，技能等级按 `attr.lvmax` 截断；
  空职业/未解锁/缺表保持原 actor 零变化、不额外消耗 RNG。6v6 的
  `MakePlayerTeam`（含免费挑战镜像敌方）、所有 world 1v1/回放入口玩家 actor、
  `WriteGerSnapshot` 的 gerAttack/gerHpMax/战力与 `FightPowerOf` 均改用该入口；
  SelfTest 以临时配表验证公式/截断/护甲破甲法抗法穿，phase 85 验证 career 3
  技能 2 级后快照与战斗回放 actor 的 `attack = floor(base*1.04)+1600`、
  `HP = floor(baseHp*1.04)+16000`。type 3..6 特殊效果在本轮 M49b 继续接入。
- M49b 已完成训练师战斗技能 type 3..6 特殊效果（无 schema 改动）：
  `MakePlayerActor` 继续按战斗职业技能等级与技能 3..6 等级填 actor 派生字段，
  等级按 `attr.lvmax` 截断：
  - type 3 碾压：`value1% × level + addvalue1%` 为触发率，`trainerlv>=4`
    时 4 倍伤害否则 3 倍；普攻与技能伤害命中后、`ApplyDamage` 前结算，
    `ResolveBattle` legacy 1v1 也接入。
  - type 4 护盾减伤：`value1% × level + addvalue1%` 为减伤率，仅当目标存在
    激活护盾（`shield_hp>0` 或 `shield_percent>0 && shield_charges>0`）时在
    `StatsResolver::ApplyDamage` 扣除，`ignore_mitigation` 可绕过。
  - type 5 回合减速：`value1 × level + addvalue1` 点速度，`trainerlv>=5`
    随机 4 个敌方否则 2 个（场上存活不足时取全部），每回合开始每阵营仅触发
    一次并挂 `TrainerProfBuffId(5)` 一回合 `speed_flat` 减益；team 与 legacy
    1v1 均在回合开始生效，回合结束移除。
  - type 6 受击净化：`value1% × level + addvalue1%` 为触发率，普攻/技能造成
    真实伤害（含被护盾吸收）后触发；目标存活且存在 stun/silence/curse 时才
    掷骰，成功清除全部此类控制 buff。
  空职业/未解锁/缺 attr 行保持原数值且不消耗 RNG；无控制时不掷净化骰。
  SelfTest 新增 fixture 断言 type 3..6 字段派生、`lvmax` 截断、basic/skill/
  legacy 碾压 3x/4x、type 4 护盾减伤与绕过、type 5 团队/legacy 先手翻转与
  `speed_flat` 结算、type 6 控制清除与首回合行动。
- M49c 已完成训练师专精配表元数据与按专精选初始精灵（无 schema/协议改动）：
  `Catalog` 解析 `xml/description/trspecail` 28 条 `<trskill>`（4 图标 + 24
  技能描述，保留 `%%d%%` 原文）与 `trspecail_character` 4×3 角色卡；
  `DefaultStarterTypeIdForTrainerSpecial` 按 `PM_LayerSelectMonster::init` 的
  默认选怪映射（1001→5100 / 1002→5120 / 1003→5020 / 1004→5130）修正
  `cs_role_select_ger 0x27C6` 的 `<1000` 回落，显式 type id 优先；验证见
  `M48_TRAINER_PROF.md` §8、`--self-test`、`vertical_slice.py`（+1）与
  `persistence_check.py` phase 83（+1）；`trskill` 主动技能数值仍缺官方表，
  不猜测实现。
- M50 已完成资质加成战斗面（无 schema/协议改动）：`MakePlayerActor` 新增
  `intelligence_lv`，在 `MakeActor` 后先按 `xml/ger_intelligence/ger_intelligence_level`
  的 `attr_addition`（万分比，`floor(base*attr/10000)`）提升攻击/生命，再叠加
  训练师职业 type 1/2 百分比/固定值；速度保持基础值。`MakePlayerTeam`、全部
  1v1/回放/副本/道场/世界 Boss/PvP/家园/膜拜/飞机矿/龙穴入口、
  `WriteGerSnapshot`、`FightPowerOf` 都传 `Ger::intelligence_lv`；无 `Ger`
  的敌方/好友快照保持 no-op。验证见 `M18_GROWTH.md` §4.2.6：`--self-test`
  断言公式/叠加/未知等级，`vertical_slice.py`（+1），`persistence_check.py`
  phase 33（+2，升级后快照增量+重启保留）与 phase 85（+1，真实副本回放叠加）。
- M51 已完成背包与精灵出售（无 schema 改动）：新增 `xml/saleitem` 白名单、`ItemProto::cost`
  与 `Catalog::GerSalePrice`；`cs_item_sell 0x296F → 0x2970` 整堆按 `Cost` 卖金币并返回
  `{status, u16 n, n×{u8 kind=1,u16 itemID,u32 count}, u32 totalGold}`；
  `cs_ger_sell 0x28AE → 0x28AF` 按 types 2..9 映射 goods 12001..12008 的 500 金币出售，
  按 typeID 聚合回包并推 `0x28BE` 删除帧与 `0x277D` 金币；空/未知/重复 uid 回 2，
  不可售回 3，全部校验通过才落库；详见 `M51_ITEM_SELL.md`。
- M52 已完成两条日常任务条件（无 schema/协议改动）：`3009` 向 N 位好友赠送体力直接读
  `role_daily` key 6（`cs_friend_send_energy` / `cs_friend_send_all_enargy` 成功后各推
  `0x4E8C`），`600` 在家园进行 1 次种植写入 key 27（仅 `cs_homestead_seeding` 成功时
  计数并推 `0x4E8C`）；`EvaluateTask` 按目标值封顶进度并转可领取，失败/重复请求不计数。
  验证见 `M16_TASK.md` §2.12、`M52_TASK_COUNTERS.md`、`vertical_slice.py`（+3）与
  `persistence_check.py` phase 87（+2，含 SIGKILL）。
- M41 切片 2 已完成装备强化（schema v62 新增 `item_level`）：
  `cs_item_reinforce 0x297C → sc_item_reinforce 0x297D` 读 `{u64 itemUID, u64 gerID}`，
  成功回 `{u8 1, u64 itemUID, u16 newLevel}` 并推 `0x277D/0x277F/0x27C3`。费用按
  `ItemManager::getEnhanceItemCostByUID` / `PM_NodeEquipmentTrainRoleItemUpdate::onRefreshCost`
  分三支：普通/粉色装备用 `enhance_level_cost(_pink)` × itemtype × star；
  宝石/石板/护盾核心（Type 61/62/108..111）用 `accelerate_consume(_pink)` × 上述比例
  × `bg_speed_equip.levelrate`；训练师装备（gerID=1000）直接取
  `enhance_trianer_level_cost(_pink)`。普通支扣 `Role::gold`，后两支扣 `Role::badge`；
  上限为 `min(装备硬上限, 角色等级)`（普通 600 / 训练师 300），状态码 1 成功、2 银两不足、
  3 等级达上限、4 装备不存在、5 未知错误。`WriteItemRecord` 现输出真实 level。
  验证见 `M41_ITEM_EQUIP.md` §7、`vertical_slice.py`（当前 490 PASS）、
  `persistence_check.py` phase 90（2 条，当前 383 PASS，含 v61→v62 迁移与 SIGKILL）、
  `stub_report` 当前 319/937。
- M41 切片 3 已完成一键强化 `cs_item_max_reinforce 0x297E → 0x297F`（无 schema
  改动）：按单次强化同一套费用/上限从当前等级连续升到 `min(角色等级, 硬上限)` 或
  货币不足，成功回 `{u8 1, u64 itemUID, u16 count, count x u16 cumulativeLevel}`，
  无可用升级时回状态 2/3/4/5；复用 `item_level` 落库并推货币。验证见
  `M41_ITEM_EQUIP.md` §8、`vertical_slice.py`（当时 456 PASS）、
  `persistence_check.py` phase 90（当时 330 PASS，含 SIGKILL）、`stub_report` 当时 305/951。
- M41 切片 5 已完成装备附魔 `cs_item_enchant 0x299F → sc_item_enchant 0x29A0`
  （schema v63 新增 `item_enchant`）：解析 `xml/item/EnchantConsume` 1..20 级
  （金币 10000000×等级、徽章 10000×等级、所选键石 1..4 个）；`getEnchantStoneUidByEnchantType`
  八系键石映射（水 7010/炎 7030/草 7020/雷 7070/飞行 7040/格斗 7080/超能 7060/岩石 7050）；
  仅 Type 1/2/33/34/35/36 可附魔，角色≥150；同类型升一级（上限 20），不同类型覆盖并
  重置 1 级；状态 1 成功、2 物品不存在、3 类型非法、4 满级、5 消耗不足、6 不可附魔、
  7 等级不足；成功 `SaveRole` 同事务写 `item_enchant` 并推钱包/装备列表。验证见
  `M41_ITEM_EQUIP.md` §10、`vertical_slice.py`（当前 490 PASS）、
  `persistence_check.py` phase 91（当前 383 PASS，5 条含 v62→v63 迁移、升级/
  覆盖/缺料/SIGKILL）、`stub_report` 319/937。
- M41 切片 6 已完成粉色装备升星 `cs_item_up_star 0x5B0F → sc_item_up_star 0x5B10`
  （schema v64 新增 `item_up_star`）：解析 `xml/pink_equip_starup_idmap`（222 件粉装
  -> tableid 1..36）与 `xml/pink_equip_starup`（`tableid*100+level`，level 0..35，
  1..35 级固定消耗 20425 极光星尘，数量 135/165/195/220/275/…/835）；请求
  `{u64 itemUID}`，成功回 `{u8 0, u64 itemUID, u16 newUpStar}` 并推星尘数量更新，
  缺失/非升星/满级/材料不足统一回 4（`sc_item_up_star` 仅处理 0 与 4）；成功
  `SaveRole` 同事务写 `item_up_star`，`WriteItemRecord`/`WriteEquipRecord` 输出
  `ItemData+0x64`。验证见 `M41_ITEM_EQUIP.md` §11、`vertical_slice.py`（当前 490 PASS）、
  `persistence_check.py` phase 92（当前 383 PASS，4 条含 v63→v64 迁移、升星/耗尽/35 级
  上限/SIGKILL）、`stub_report` 319/937。
- M41 切片 7 已完成装备升品 `cs_item_up_rank 0x2981 → sc_item_up_rank 0x2982`
  （schema v65 新增 `item_rank`）：解析 `xml/item/item_rank`（金币）、
  `trainer_item_rank` 与 `accelerate_rank`（徽章）；请求
  `{u64 itemUID, u64 costUID, u64 itemGerID, u64 costGerID}`，成功回
  `{u8 1, u64 itemUID, u64 costUID, u16 level, u8 newRank}`；校验状态
  2 满阶/3 主道具/4 材料/5 不同道具/6 金币/7 非装备/9 徽章/10 完美精炼材料；
  费用按 `cost(star,newRank) - cost(star,targetRank) - cost(star,matRank)`，
  训练师装备与 Type 61/62/108..111 扣徽章，其余扣金币；成功 `SaveRole` 同事务写
  `item_rank`，`WriteItemRecord`/`WriteEquipRecord` 输出 `ItemData+0x2c`。
  验证见 `M41_ITEM_EQUIP.md` §12、`vertical_slice.py`（当前 490 PASS）、
  `persistence_check.py` phase 93（当前 383 PASS，5 条含 v64→v65 迁移、升品链/
  SIGKILL/2·10·6·9 拒绝）、`stub_report` 319/937。
- M41 切片 8 已完成传奇装备锻造 `cs_item_make_legend 0x29AE → sc_item_make_legend
  0x29AF`（无 schema 改动）：解析 `xml/description/legendary_item` 的
  `item -> legitem` / `costtype`（1/2/5 正向，-1 已传奇）与 `xml/legendary`
  的 `<consume>` 列表；请求 `{u64 itemUID, u64 itemGerID}`，回复
  `{u8 status[, u64 oldUID, u16 newItemID]}`；状态 2 主道具不存在、3 消耗配置异常、
  4 非 rank≥10 粉装前体、5 已是传奇、6 材料不足；成功后扣钱包/材料并把背包堆叠及
  `item_rank`/`item_level`/`item_enchant`/`item_up_star`/`item_equip` 从旧 id 重键到
  新 id，`SaveRole` 失败全量回滚。验证见 `M41_ITEM_EQUIP.md` §13、
  `vertical_slice.py`（当前 490 PASS，新增 2 条）、`persistence_check.py` phase 94
  （当前 383 PASS，3 条）、`stub_report` 当前 319/937。
- M41 切片 9 已完成完美精炼 `cs_item_pft_uprank 0x29A6 → sc_item_pft_uprank
  0x29A7`（无 schema 改动）：解析 `xml/item/rank_item_perfect` 36 件装备的
  普通 5 阶段（coin/rankstone=20044/材料件数），请求
  `{u64 itemUID, u64 itemGerID, u16 count, count x u64 materialUID}`，回复
  `{u8 status[, u8 newRank, u64 itemUID, u16 count, count x u16 materialID]}`；
  rank 须 10..14（stage key=rank-9，新 rank=rank+1 至 15），材料为同 id 副本或
  `legendary_item` 反向前体（10769 消耗 10719），状态 2..8 分别覆盖主道具/材料缺失、
  材料已升品、满级、材料/金币/进阶石不足、条件不符与无法继续；成功扣金币/20044/
  材料并 `SaveRole` 后推货币与背包刷新。验证见 `M41_ITEM_EQUIP.md` §14、
  `vertical_slice.py`（当前 490 PASS，新增 2 条）、`persistence_check.py` phase 95
  （当前 383 PASS，3 条）、`stub_report` 当前 319/937。
- M41 切片 12 已完成符文精炼升品 `cs_item_stone_uprank 0x29A8 →
  sc_item_stone_uprank 0x29A9`（schema v67 新增 `item_exp`）：解析
  `xml/item/stone_level_consume` 的 `<stone>`/`<stoneessence>` 10 档累计金币与
  `stone_exp`/`stone_essence_exp` 等级表；请求 `{u64 mainUID, u64 mainGerID,
  u64 costUID}`，成功回 `{u8 1, 38字节 ItemData, u64 mainUID, u64 costUID}`
  并 `PushCurrency` + `PushBagRefresh`；新 rank=`min(RankMax, 主rank+材料rank+1)`，
  金币=新 rank 累计值−主 rank 累计值−材料 rank 累计值，材料需同 Type+Star；
  exp 相加后按表重算 level；状态 2 主符文缺失、3 非符文、4 满品阶、5 材料缺失、
  6 不同种、7 金币不足、8 无消耗配置；成功写 `item_rank`/`item_level`/
  `item_exp` 并在 `WriteItemRecord`/`WriteEquipRecord` 输出 `ItemData+0x5c`。
  验证见 `M41_ITEM_EQUIP.md` §17、`vertical_slice.py`（当前 490 PASS，新增 3 条）、
  `persistence_check.py` phase 98（当前 383 PASS，4 条）、`stub_report` 当前
  319/937。
- M41 切片 30 已完成 Alpha 精灵巨化经验 `cs_alphaGer_up_enormous_exp 0x48C7 → 0x48C8`
  （schema v72 在 `ger` 表新增 `enormous_exp/enormous_level/enormous_skin` 三列 +
  v71→v72 条件 ADD COLUMN 迁移）：解析 `xml/alphager_enormous/enormous_exp` 1..150 级
  与 `enormous_materials`，成功扣材料、按经验封顶 20232050 并换算等级、写三列落库；
  状态 0/1/2/3/4/5/6（6 为保存失败回滚）；成功 pre-push `0x48B0` Alpha 更新与道具
  数量帧。验证见 `M41_ITEM_EQUIP.md` §35、`vertical_slice.py`（当前 531 PASS，
  新增 3 条）、`persistence_check.py` phase 114（当前 431 PASS，4 条）、
  `stub_report` 当前 340/916。
- M41 切片 34 已完成 Alpha 神装芯片强化消耗
  `cs_alphaEquip_diamond_reinforce_cost 0x4917 → 0x491a`（无 schema 改动，只读）：
  解析 `xml/item/diamond_quality` 的五档星级 `2/3/4/5/7`，应答材料 21225 与
  1..9 级确定性成本 `quality_id*10*level`，并显式登记非相邻应答 `0x4917→0x491a`。
  验证见 `M41_ITEM_EQUIP.md` §39、`vertical_slice.py`（当前 535 PASS，新增 1 条）、
  `persistence_check.py` phase 118（当前 441 PASS，2 条）、`stub_report` 当前
  344/912。
- M41 切片 33 已完成 Alpha 神装上装 `cs_alphaEquip_up_equip 0x4915 → 0x4916`
  （无 schema 改动，复用 `role.equips` / `item_equip`）：请求 `{u64 gerUID, u8 pos,
  u64 itemUID, u8 mode}`，校验 8 星模板精灵与 Type 125..130（槽 `0x27..0x2c`）、
  Type 139（`0x30..0x32`）、Type 142（`0x36..0x41`），支持移动/替换槽位并以
  `SaveRole` 失败回滚，mode 2（largefight 无状态）明确回 5 拒绝，应答固定回显五字段。
  验证见 `M41_ITEM_EQUIP.md` §38、`vertical_slice.py`（当前 534 PASS，新增 1 条）、
  `persistence_check.py` phase 117（当前 439 PASS，3 条）、`stub_report` 当前
  343/913。
- M41 切片 32 已完成 Alpha 神装镶嵌芯片 `cs_alphaEquip_inlay_diamond 0x4913 → 0x4914`
  （schema v73 新增 `item_alpha_diamond` 表 + v72→v73 幂等迁移）：解析
  `xml/diamond_choose` 校验装备 Type 125..130 → 芯片 Type 131..136，槽位
  `0x2d..0x2f` 一芯一槽、替换/移槽回显旧芯片与旧装备、`SaveRole` 全表重写，
  `0x4910` 输出真实芯片并让已镶芯片继承装备 gerID/pos。验证见
  `M41_ITEM_EQUIP.md` §37、`vertical_slice.py`（当前 533 PASS，新增 1 条）、
  `persistence_check.py` phase 116（当前 436 PASS，3 条）、`stub_report` 当前
  342/914。
- M41 切片 31 已完成 Alpha 神装背包列表 `cs_alphaEquip_bagList 0x490D → 0x4910`
  （无 schema 改动，+3 应答映射）：`Catalog::ItemProto` 新增 `AttributeProto`
  解析 `xml/item/item` 的 `<Attribute>`；`0x490D` 只筛 Type 125..136，输出
  `{u16 count, count × (u64 itemID + ReadFromAlphaEquipSteam 体)}`（模板属性、
  等级/经验/品阶、装备 gerID/pos 与空 diamond/alpha-rank/alpha-soul/mini 尾），
  只读不写库。验证见 `M41_ITEM_EQUIP.md` §36、`vertical_slice.py`（当前 532 PASS，
  新增 1 条）、`persistence_check.py` phase 115（当前 433 PASS，2 条）、
  `stub_report` 当前 341/915。
- M41 切片 29 已完成 Alpha 精灵 `cs_alphaGer_level_up 0x48B5` 取证冻结
  （静态 callers=0、无请求构造点，`sc_alphaGer_level_up` 仅写未消费的
  `this+0x38`/`this+0x42` 字段且无状态效果），无代码/handler/schema 改动，
  移入 `M54_CLOSURE_SCOPE.md` §6 延期清单；`vertical_slice` 528 /
  `persistence_check` 427 / `stub_report` 339/917 不变。验证见
  `M41_ITEM_EQUIP.md` §34。
- M41 切片 28 已完成 Alpha 精灵 `cs_alphaGer_bagList 0x48A9 → 0x48AB`、
  `cs_alphaGer_attr 0x48AD → 0x48AE`、`cs_alphaGer_up_fight 0x48B1 → 0x48B2`、
  `cs_alphaGer_down_fight 0x48B3 → 0x48B4`（无 schema 改动，复用 `role_formation`；
  bagList 只输出 8 星 Alpha 精灵并带 101/102 属性，attr/up/down 带完整状态码与
  快照回滚）。验证见 `M41_ITEM_EQUIP.md` §33、`vertical_slice.py`（当前 528 PASS，
  新增 4 条）、`persistence_check.py` phase 113（当前 427 PASS，5 条）、
  `stub_report` 当前 339/917。
- M41 切片 27 已完成 ItemManager 残留取证并冻结 `cs_item_compound 0x2987` /
  `cs_item_use_info 0x298D`（无代码/handler/schema 改动）：`0x2987` 静态 callers=0，
  `onServerMsgRecv` 只注册应答 `0x2988`，v9.7.1 `xml/item/item` 5,943 行
  `ComposeItemID`/`ComposeNeedNum` 全为 0 且分支 Type 4..17/20..23/25..32 均无行；
  `0x298D` 唯一调用点为 `TK_SceneLoading::initDataOnFrame`，客户端构造时已读取
  `xml/item/Item_UseTimes.xml` 15 行静态表，服务端无 lastTime 状态/覆盖需求。
  两项移入 `M54_CLOSURE_SCOPE.md` §6 延期清单，不写空 handler；
  `vertical_slice` 524 / `persistence_check` 422 / `stub_report` 335/921 不变。
  验证见 `M41_ITEM_EQUIP.md` §32。
- M41 切片 26 已完成阵型装备洗炼 `cs_formationequip_refine_attr 0x46B7` /
  `cs_formationequip_refine 0x46B9 → sc_formationequip_refine_attr 0x46B8`、
  `cs_formationequip_confirm_attr 0x46BA → sc_formationequip_confirm_attr
  0x46BB`（schema v71 新增 `item_formation_attr` / `item_formation_refine`
  两表，v70→v71 幂等 CREATE TABLE）：解析 `xml/formation/formation_slot` 28 行
  （SType 1..4 × Star 1..7 槽位池，槽位数 = Star）与 `xml/formation/formation_poor`
  16 个属性池（`(attr,min_val,max_val)`），`commonconfig` 读
  `formationequip_refine_costid=20325`/`costnum=5`；精炼 1/10 次扣 5/50 颗 20325，
  候选行 `idx` 为 1..N 选择序号、`oldSlot` 为目标槽，确认把候选写入目标槽并
  持久化；无 pending 的 0x46B7 回 `{1,u64,0,0}`，重放回候选与旧槽；Type-106
  阵型宝石（14101/14201，SType 1..4、Star 决定槽数）在 ItemData attributeCount
  输出 Star 条 `(slot,attrType,value)`，无覆盖槽按 itemID/SType/Star/slot 从池范围
  确定性取值。验证见 `M41_ITEM_EQUIP.md` §31、`vertical_slice.py`（当前 524 PASS，
  新增 6 条）、`persistence_check.py` phase 112（当前 422 PASS，6 条）、
  `stub_report` 当前 335/921。
- M41 切片 25 已完成 Z 纯晶升阶/精炼 `cs_zequip_advance 0x29C0 →
  cs_zequip_advance 0x29C1`、`cs_zequip_refine_attr 0x29C2` / `cs_zequip_refine
  0x29C4 → cs_zequip_refine_attr 0x29C3`、`cs_zequip_confirm_attr 0x29C5 →
  sc_zequip_confirm_attr 0x29C6`（schema v70 新增 `item_z_attr` / `item_z_refine`
  两表，v69→v70 幂等 CREATE TABLE）：解析 `xml/zequip_ger_upgrade` 9 行与
  `commonconfig` `zequip_refine_costid=20134`/`costnum=5`；精炼 1/10 次扣
  5/50 颗 20134、候选行以 `slotIndex=选择序号` 回放、确认把候选写入原槽 1..4
  并持久化；升阶校验 1 目标 + 5 同款 + 10,000,000 金币（20007→role.gold），
  状态 0/1/2/3/4/5/6，成功后迁移装备行与精炼覆盖；Type-95 纯晶背包拆份并在
  ItemData attributeCount 写 4 条属性。验证见 `M41_ITEM_EQUIP.md` §30、
  `vertical_slice.py`（当前 518 PASS，新增 8 条）、`persistence_check.py`
  phase 111（当前 416 PASS，7 条）、`stub_report` 当前 332/924。
- M41 切片 24 已完成日常奖励面板 `cs_daily_get_list 0x2AF9 →
  sc_daily_get_list 0x2AFA` 与 `cs_daily_draw 0x2AFD → sc_daily_draw 0x2AFE`
  （schema v69 新增 `role.daily_reward_claimed_day/daily_reward_generic_id/
  daily_reward_title_mask`，v68→v69 条件 ADD COLUMN 兼容回拨 fixture）：
  `cs_daily_get_list` 无参返回两条 `{u8 type,u8 value,u8 isGet}`（type1 =
  `reward_title` 当前称号行 0、type2 = `reward_daily` 当日/下一条 1..30 首月、
  31..90 五行循环，30→31、90→31）；`cs_daily_draw` 读 `{u8 type}`，成功回
  `{u8 1,u8 type,u8 value,u8 1}`，失败单字节 status（2 非法/3 已领/4 缺配表/
  5 保存失败）；type1 发 `reward_title[0]` badge100 并置位，type2 发当日
  2–3 条物品/货币/精灵（type2 精灵 `FindAnyGer` 上限 200，推 0x28EA +
  `PushGerBookAcquired`），每日本地日一次；修改前快照背包/精灵/货币/每日字段
  回滚，成功 pre-push 道具/货币/精灵帧。验证见 `M41_ITEM_EQUIP.md` §29、
  `vertical_slice.py`（当前 510 PASS，新增 2 条）、`persistence_check.py`
  phase 110（当前 409 PASS，7 条）、`stub_report` 当前 328/928。
- M41 切片 23 已完成专属装备标记/升级 `cs_exclue_equip_flag 0x27A0 →
  sc_exclue_equip_flag 0x27A1` 与 `cs_exclue_equip_levelup 0x2985 →
  sc_exclue_equip_levelup 0x2986`（无 schema 改动）：flag 无参，按角色是否拥有
  已升级（`item_level>1` 或 `item_exp>0`）的 Type 101..104 专属装备回 0/1；升级
  请求 `{u64 itemUID,u32 costID,u16 count}` 应答 `{u8 status}`（0 成功/1 参数非法/
  2 非专属装备/3 能量源石不足/4 满级/5 保存失败），解析 `xml/ger_exclusive/equip_exp`
  与 `xml/commonconfig`（34100/10），扣 count 个 34100 并累加经验跨级、满级封顶，
  写 `item_level`/`item_exp` 并快照回滚，成功 pre-push 0x2984+0x296D。验证见
  `M41_ITEM_EQUIP.md` §28、`vertical_slice.py`（当前 508 PASS，新增 3 条）、
  `persistence_check.py` phase 109（当前 402 PASS，5 条）、`stub_report` 当前
  326/930。
- M41 切片 22 已完成飞机装备加载 `cs_plane_item_equip 0x5B09 →
  sc_plane_item_equip 0x5B0A`（无 schema 改动）：空请求，应答与 `sc_item_equip`
  同布局 `{u16 count, count×EquipRecord}`；从 `role.karos.plane_equip` 过滤
  slot 1..4、模板/sign 存在且 Type-105 背包可用的行，按 `(plane_id, slot)`
  顺序输出 `WriteEquipRecord`（uid/itemID=item_id、ger_id=0、pos=slot），只读
  不写库；供启动时恢复飞机装备 `ItemData+0x48`（planeID 随后由 `0x5B0C` 设置）。
  验证见 `M41_ITEM_EQUIP.md` §27、`vertical_slice.py`（当前 505 PASS，新增 1
  条）、`persistence_check.py` phase 108（当前 397 PASS，2 条）、`stub_report`
  当前 324/932。
- M41 切片 21 已完成技能宝石批量合成 `cs_diamond_batch_combine 0x5471 →
  sc_diamond_batch_combine 0x5472`（无 schema 改动）：请求 `{u16 count, count×u64
  itemUID}`，应答单字节 `u8 status`（1 批量成功、2 没有对应的目标技能宝石、
  3 技能宝石不足、4 异常、5 消耗金币不足、8 部分合成成功）；沿 `PreID/NextID`
  级联 3 合 1，按目标行 `coin` 从 `role.gold` 根级向上尽量支付，金币不足截断时
  返回 8，净差值改背包，成功推 `PushCurrency` + `PushBagRefresh` 并 `SaveRole`，
  失败快照回滚。验证见 `M41_ITEM_EQUIP.md` §26、`vertical_slice.py`（当前 504
  PASS，新增 4 条）、`persistence_check.py` phase 107（当前 395 PASS，4 条）、
  `stub_report` 当前 323/933。
- M41 切片 20 已完成技能宝石合成 `cs_diamond_combine 0x5462 → sc_diamond_combine 0x5463`
  （无 schema 改动）：请求 `{u16 materialTypeID, u16 count}`，应答单字节
  `u8 status`（1 成功、2 没有对应的目标技能宝石、3 技能宝石不足、4 异常、
  5 消耗金币不足）；`xml/item/skillstone` 解析 `NextID/PreID/coin`，每 3×count
  个材料合成 count 个 `NextID`，扣目标行 `coin×count` 金币；成功推 `PushCurrency`
  与 `PushBagRefresh` 并写回 `SaveRole`，失败全量快照回滚。验证见
  `M41_ITEM_EQUIP.md` §25、`vertical_slice.py`（当前 500 PASS，新增 4 条）、
  `persistence_check.py` phase 106（当前 391 PASS，3 条）、`stub_report` 当前
  322/934。
- M41 切片 19 已完成装备兑换 `cs_item_x_get 0x29A2 → sc_item_x_get 0x29A3`
  （无 schema 改动）：请求 `{u16 targetID, u16 count, count×u64 costUID}`，
  应答单字节 `u8 status`（1 成功、2 目标不存在、3 消耗品不存在、4 消耗品不足/
  货币或点券不足、5 类型不符、6 消耗品已升品）；mode 5 键石消耗其它键石+500 钻石，
  mode 6/7/9 Apollo/创世/Kryss 各需 4 件同星 rank0 非粉装未装备 Type1/2/3/33..36，
  mode 8 训练师需 4 件 Type47..55+100 点券；整栈消耗，快照回滚失败，成功推货币/
  点券与 `PushBagRefresh`。验证见 `M41_ITEM_EQUIP.md` §24、`vertical_slice.py`
  （当前 496 PASS，新增 3 条）、`persistence_check.py` phase 105（当前 388 PASS，2 条）、
  `stub_report` 当前 321/935。
- M41 切片 18 已完成一键换装 `cs_item_auto_up_equip 0x2990 → sc_item_auto_up_equip 0x2991`
  （无 schema 改动）：请求 `{u64 gerUID, u8 mode}`，应答单字节 `u8 status`
  （0 成功、1 参数/保存失败、2 该页无候选、3 没有更高星/阶可换）；支持精灵
  mode 1 普通/2 符文/4 Z 纯晶与训练师 gerID=1000 的 mode 1/2，其他返回 1；
  按客户端槽表与 `equiptype` 解锁等级挑选最高 `(Star,SubStar,rank,level,UID)`，
  符文/精华/训练师宝石/Z 纯晶按颜色/类型族互斥；成功写 `item_equip` 并
  `PushBagRefresh`，失败快照回滚。验证见 `M41_ITEM_EQUIP.md` §23、
  `vertical_slice.py`（当前 493 PASS，新增 3 条）、`persistence_check.py`
  phase 104（当前 386 PASS，3 条）、`stub_report` 当前 320/936。
- M41 切片 17 已完成装备退化 `cs_item_down_rank 0x29A4 → sc_item_down_rank 0x29A5`
  （无 schema 改动）：请求 `{u64 itemUID, u64 itemGerID}`，成功回
  `{u8 1, u16 count, count×readRewardTemplateValue, u64 itemUID, u8 newRank}`
  并 `PushBagRefresh`；状态 2 装备品阶为 0、3 没有这个装备、4 消耗品不足
  （返还装备箱入库或保存失败）、5 道具类型不符合（符文或 `RankMax==0`）；
  扣 1 级 `item_rank`（到 0 删除行）并返还 `Star+10` 装备箱（11..17），
  失败用背包/rank/dirty 快照回滚。验证见 `M41_ITEM_EQUIP.md` §22、
  `vertical_slice.py`（当前 490 PASS，新增 3 条）、`persistence_check.py`
  phase 103（当前 383 PASS，4 条）、`stub_report` 当前 319/937。
- M41 切片 16 已完成宝物精炼 `cs_item_eat 0x2989 → sc_item_eat 0x298A`
  （无 schema 改动）：请求 `{u64 itemUID, u64 itemGerID, u16 count,
  count×u64 materialUID}`，成功回 `{u8 1, u64 itemUID, u8 newRank,
  u16 newExp}`；状态 2 材料已装备、3 材料数量/等级/星级/类型非法（含重复/自身）、
  4 目标已满阶（rank 9）、5 目标/材料缺失或保存失败；每份材料贡献
  `material.exp + 10`，按 `xml/item/treasure_exp` 累计阈值（Star5 使用 exp5）
  重算 rank 并封顶 rank9 阈值，成功整堆消耗材料并写 `item_rank`/`item_exp`，
  失败全量快照回滚。验证见 `M41_ITEM_EQUIP.md` §21、
  `vertical_slice.py`（当前 490 PASS，新增 5 条）、`persistence_check.py`
  phase 102（当前 383 PASS，5 条）、`stub_report` 当前 319/937。
- M41 切片 15 已完成符石吞噬 `cs_stone_eat 0x2992 → sc_stone_eat 0x2993`
  （无 schema 改动）：请求 `{u64 itemUID, u64 itemGerID, u16 count,
  count×u64 materialUID}`，成功回 `{u8 1, u64 itemUID, 38字节 ItemData,
  u64 newExp, u8 newLevel}` 并 `PushBagRefresh`；状态 2 被吞噬符文中已有上阵符文、
  3 数量不正确（含重复/自身/非符文材料）、4 背包找不到、5 目标缺失/非符文、
  6 经验已满、7 保存失败、8 经验卡牌不能吞噬其他卡牌；材料经验按
  `material.exp + baseExp(star,type)*(rank+1)`，目标等级按
  `stone_exp`/`stone_essence_exp` 重算并封顶 10 级阈值，成功写
  `item_level`/`item_exp`，失败全量快照回滚。验证见 `M41_ITEM_EQUIP.md` §20、
  `vertical_slice.py`（当前 490 PASS，新增 5 条）、`persistence_check.py`
  phase 101（当前 383 PASS，5 条）、`stub_report` 当前 319/937。
- M41 切片 14 已完成粉色装备升品 `cs_item_up_rank_pink 0x29B6 →
  sc_item_up_rank_pink 0x29B7`（schema v68 新增 `item_rank_over_tim`）：解析
  `super_equip`/`super_speed_equip`/`super_stone_equip`/
  `super_stone_essence`/`super_trainer_equip`/`blackgold_equip_rank_level` 与
  `super_equip`/`super_stone`/`super_trainer_equip`/`blackgold_equip_rank_cost`
  及 `bg_speed_equip.rankrate`；请求 `{u64 itemUID, u64 itemGerID,
  u16 materialID, u32 count}`，成功回 `{u8 1, u64 itemUID, u8 newRank,
  u32 rankOverTim}` 并 `PushBagRefresh`；状态 2 主道具缺失/非粉装、3 满品阶、
  4 材料不足、5 材料不匹配、6 配置缺失；成功扣材料、按累计阈值重算 rank
  （含跨级/未升级累积），`SaveRole` 失败全量回滚；SubStar=2 黑金装备初始 rank
  修正为 0；`WriteItemRecord`/`WriteEquipRecord` 输出 `ItemData+0x4c`。验证见
  `M41_ITEM_EQUIP.md` §19、`vertical_slice.py`（当前 490 PASS，新增 3 条）、
  `persistence_check.py` phase 100（当前 383 PASS，5 条）、`stub_report` 当前
  319/937。
- M41 切片 13 已完成符文传奇锻造 `cs_item_stone_legend 0x29B2 →
  sc_item_stone_legend 0x29B3`（无 schema 改动）：请求
  `{u64 itemUID, u64 itemGerID}`，成功回 `{u8 1, u64 newUID, u64 oldUID,
  u8 pos, u64 gerID}` 并 `PushBagRefresh`；主符文需 Type 41..44/57..60、
  `Star=7` 且 `rank>=10`，普通消耗 32066×200 映射 Type 73..76（5063..5066），
  精华消耗 32067×200 映射 Type 77..80（5059..5062）；状态 2 主道具缺失、
  3 无消耗配置、4 不能打造传奇、5 已是神符文、6 材料不足；成功扣材料并把
  旧 uid 的背包堆叠、`item_equip`/`item_level`/`item_enchant`/`item_up_star`/
  `item_rank`/`item_legend`/`item_exp` 重键到新 uid（保留 gerID/pos），失败全量
  回滚。验证见 `M41_ITEM_EQUIP.md` §18、`vertical_slice.py`（当前 490 PASS，
  新增 3 条）、`persistence_check.py` phase 99（当前 383 PASS，3 条）、
  `stub_report` 当前 319/937。
- M41 切片 11 已完成神赐锻造 `cs_item_god_forge 0x29B8 → sc_item_god_forge
  0x29B9`（无 schema 改动）：解析 `xml/item/transformpink`（48 行）、
  `xml/blackgold_forge`（104 行）与 `xml/pink_trainer_pink`（12 行）为统一
  `ForgeRecipeProto`；`ItemProto` 解析 `RankMax`；请求
  `{u64 itemUID, u64 itemGerID}`，成功回 `{u8 1, u64 oldUID, u16 newItemID}`
  并 `PushBagRefresh`；状态 2 不是神装、3 精炼等级不足、4 传奇锻造等级不足、
  5 材料不足；成功后扣材料并把背包/`item_equip`/`item_level`/`item_enchant`/
  `item_up_star`/`item_rank`/`item_legend` 从旧 id 重键到新 id（冲突则合并
  stack 并清理旧状态），`SaveRole` 失败全量回滚；`item_rank` 读写上限放宽到
  100 以容纳超凡/粉装 rank。验证见 `M41_ITEM_EQUIP.md` §16、
  `vertical_slice.py`（当前 490 PASS，新增 2 条）、`persistence_check.py`
  phase 97（当前 383 PASS，3 条）、`stub_report` 当前 319/937。
- M41 切片 10 已完成传奇锻造进阶 `cs_legend_uprank 0x29B0 → sc_legend_uprank
  0x29B1`（schema v66 新增 `item_legend`）：解析 `xml/item/rank_item_perfect`
  的 legendary=101..105 / needrank=11..15 阶段与 phyitem/magitem 五槽消耗；
  请求 `{u64 itemUID, u64 itemGerID}`，成功回 `{u8 1, u64 itemUID,
  u8 newLegendLevel}` 并 `PushBagRefresh`；主装备逆向 `legendary_item` 行解析
  前体 costtype 1/2/5，映射材料组 32027..32030/32035、32031..32034/32035、
  32096..32099/32035；状态 0 未开放、2 无装备、3 不能进阶、4 满级、5 完美精炼
  rank 未达 needrank、6 材料不足；成功扣五槽材料、写 `item_legend` 并在
  `WriteItemRecord`/`WriteEquipRecord` 输出 `ItemData+0x62`。验证见
  `M41_ITEM_EQUIP.md` §15、`vertical_slice.py`（当前 490 PASS，新增 2 条）、
  `persistence_check.py` phase 96（当前 383 PASS，3 条）、`stub_report` 当前 319/937。
- M41 切片 4 已完成精灵一键强化 `cs_item_auto_max_reinforce_for_ger 0x29AB →
  sc_item_auto_max_reinforce_for_ger 0x29AD`（无 schema 改动）：`ItemManager` 请求
  `{u64 gerID, u8 mode}`（mode 1 精灵装备 / 2 训练师装备），服务端对目标精灵/训练师
  当前每件已装备物品逐个走 `cs_item_max_reinforce` 同一套费用与上限，逐件结算并一次
  `SaveRole`，回 `{u64 gerID, u8 status, u16 count, count x {u64 equipID,
  u16 equipTypeID, u8 result, u16 count, count x u16 increment}}`；成功升级行
  `result=1` 且增量列表为全 1（`ItemReinforeResult::init` 反向累加，保证落到新等级），
  失败行沿用 2/3/4/5 状态，余额不足时保留已付的可负担步数。`ResponseCommandFor`
  显式映射 `0x29AB → 0x29AD`。验证见 `M41_ITEM_EQUIP.md` §9、
  `vertical_slice.py`（当前 490 PASS）、`persistence_check.py` phase 90（当前 383 PASS，
  含训练师装备 15201 从 2 升到 3 的 114 徽章部分步进与 SIGKILL）、`stub_report` 319/937。
- M16 切片 9 已完成日常条件 `900` 卡洛斯 / `902` 巨龙遗迹（无 schema/协议改动）：
  `cs_carlos_sign` / `cs_carlos_relic_sign` 报名成功分别写 `role_daily` key 29/30 并推
  `0x4E8C` 对应两行（40052/40070、40054/40072），`EvaluateTask` 读回计数；重复报名不
  重复计数。验证见 `M16_TASK.md` §2.11、`vertical_slice.py` 28h'/28v'（当时 454 PASS）与
  `persistence_check.py` phase 89（当时 326 PASS，含 SIGKILL）。
- M53 切片 2 已完成家园首领主动循环（schema v61 新增 `role_homeboss`）：
  `cs_homeboss_info 0x3D55 → 0x3D56` 第一行改为当前 stage 活首领/待领箱
  （`activTime=now+86400`、`fromeRole=owner.id`、`ownRole=0`），第二行保留合法关闭槽；
  `cs_homeboss_attack 0x3D59 → 0x3D5A` 真实 1v1/6v6 回放 + 扣次数 + 写
  `role_daily` key 28 + 推条件 `601`（40032/40046/40064）；`cs_homeboss_get_reward
  0x3D5F → 0x3D60` 发 200+100*stage 金币/20+5*stage 钻石/10+5*stage 徽章/
  2+stage 个 32024 并推进 stage（推钱包/道具/刷新 `0x3D56`）；`cs_homeboss_buy_times
  0x3D5D → 0x3D5E` 按 50/80/110 钻石阶梯买次数并计入每日消耗钻（`145`）。
  本地闭环参数集中在 `HomeBoss*` helper，官方表出现后可直接替换。详见
  `M53_HOMEBOSS.md`、`vertical_slice.py`（当时 454 PASS）与 `persistence_check.py`
  phase 88（5 条，当时 326 PASS，含 v60→v61 迁移与两次 SIGKILL）；`stub_report`
  303/953。
- M53 切片 1 曾完成只读关闭快照（无 schema 改动，`0x3D55/0x3D5B` 解除静默并避免
  null card），现已被切片 2 的 active 状态替换。
- M13 13.7 PVP 前八战报/回放已落地（schema v60）：`0x2A36` → `0x2A37`
  列表（`u16 count`，每条 `winner/loser/winnerRank/u16 0/u64 uid/u32 time`），
  `0x2A39` → `0x2A3A`（`u8 status`，成功 1 后直接跟 `structDatas`，失败 2）；
  每个竞技场战斗（NPC/真人，1v1/6v6）把回给 `0x2A35` 的同一份回放存入
  `arena_replay`，全局保留最近 8 条。官方“前八名”筛选规则无证据，单机服采用
  “库里最近 8 场战斗”feed；断言见 `M13_ARENA.md` §3.6/§5，持久化见
  `M7_PERSISTENCE.md`（阶段 16 + v59→v60 fixture）。
- M46g 真机复核已完成（§8.32）：真机抓包确认普通详情 `pos=7/mirror=0`、暗影详情
  `pos=0..7/mirror=1`，槽位修正为 0..7；状态码按 `sc_medal_wear` 消息对齐
  （1 同槽/2 不可穿戴或星级与 subtype/3 奖章不存在/4 精灵不存在）；任务行按
  `condition` 映射为 26 条 `type/need/list`（43027..43030 为活动奖章不输出）；
  mirage（`xml/mirgeneral` 62 行）跳过 normal/alpha 星级门槛；幻影主阵容重复
  穿戴请求保持幂等。§8.32 补充取证已收口线格式：`0x4D61` 为纯服务端推送
  （`{u8 type, u32 progress, u16 n, n×u64}`，无客户端请求发射点）、`0x4D63`
  第二段为未激活阵型 `{u32 comboId, u16 reqCount, reqCount×u32 medalId}`、`0x4DBE`
  成员奖章子项无任何可选线字段（客户端只建零初始化占位对象）；`progress=need`
  仍为合成值，`0x4D61` 真实触发源、mirror/shadow 服务端约束、组合战斗实际 buff
  与升级/分解成本仍待证据（§8.32、`M47_TEAM_SHADOW.md`）。
- M46 主表 2001–2008 神兽 `skill5` 被动语义已核对并补齐（§8.33）：初始能量
  +100 之外，修正 2001/2004 必杀后控制只认 `AfterUltimate` 不认 `Ultimate` 的
  缺口并过滤 family 避免二次扣能量；新增 2002 必杀 50% 爆发、2005 额外普攻、
  2006 暴击后 10% 流血两回合；2008 补上 2% 概率门槛；自测逐条覆盖。
- M46f mega 第 5 槽觉醒/重铸消耗已核验（§8.28 phase 82）：class-1 五槽逐级消耗
  与槽 5 每次重铸 `20043×30 + 7805×1 + 7270×1`（不扣金币）已用协议/SIGKILL
  测试锁定。
- PVP/全重置协议核对完成（2026-12）：全重置 = `PM_LayerAllReset` 调
  `cs_awake_recast_ger 0x507B`（`count=10` 可调 1..20，复用的 `0x507B/0x507C`
  已实现，无新 opcode）；免费挑战 `cs_pvp_free_fight 0x2A3B`（线上
  `{u32 targetRoleID, u32 0}`，无 string）与 `cs_pvp_get_free_fight_level
  0x2A3D`（返回 `xml/functions` 聊天限制 45）已落地：成功回 `u8 1 +
  structDatas`，走 `ResolveTeamBattle`/`WriteTeamStructDatas`，不扣次数、
  不改排名、不发奖，证据与断言见 `M13_ARENA.md` §3.5。
- M46 后续待办（按优先级）：继续补 §8.32 剩余官方证据项（`0x4D61` 触发源、
  mirror/shadow 约束、组合战斗 buff、升级/分解成本）；低优先幻影奖章面板
  0x4DBD seed。

**已知不可达/阻塞（不再反复消耗，除非有新入口证据）**：

- A2 `Proto_soulEquip` 融合/洗练/重铸/萃取链 7 条（`0x60E1/0x60E3/0x60E5/0x60E7/
  0x60E9/0x60EB/0x60EF`）：客户端训练师装备 tab 8..11 入口可达，但 396 张解码
  xml 仅有 `xml/soulequip_book` 类型→词条书白名单，无词条数值/随机池/产物/
  次数表；成本 12601/12602/12603 与模式绑定硬编码在客户端 `init()`；按 M54 A2
  切片 9 取证冻结并登记于 `M54_CLOSURE_SCOPE.md` §6，不写空 handler。
- A1 `cs_item_compound 0x2987`（callers=0、配表 Compose* 全 0 且旧 Types 缺失）与
  `cs_item_use_info 0x298D`（启动静态表已客户端自读、无服务端覆盖状态）：按 M41
  切片 27 取证冻结并登记于 `M54_CLOSURE_SCOPE.md` §6，不写空 handler。
- A1 `cs_alphaGer_level_up 0x48B5`（静态 callers=0、无请求构造点，
  `sc_alphaGer_level_up` 仅写未消费字段且无状态效果）：按 M41 切片 29 取证冻结并
  登记于 `M54_CLOSURE_SCOPE.md` §6，不写空 handler。
- A3b `PM_MapHallsManager` 道馆系统 9 条（`0x5eec/0x5eed`、`0x5eee/0x5eef`、
  `0x5ef0/0x5ef1`、`0x5ef2/0x5ef3`、`0x5ef4/0x5ef5`、`0x5ef6/0x5ef7`、
  `0x5ef8→0x28cb`、`0x5ef9/0x5efa`、`0x5efb/0x5efc`）：依赖
  `PM_LeagueContestManager` 跨角色馆主/首席/学徒与每日收益，配表仅 `xml/halls`
  8 条展示字段，缺挑战/拜师队伍与奖励状态；按 M54 A3 切片 17 取证冻结并登记于
  `M54_CLOSURE_SCOPE.md` §6，不写空 handler。
- A3b `PM_3v3MatchInterface` 三条展示查询（`0x34bd/0x34c0 + 0x34be`、
  `0x34c6/0x34c7`、`0x34c9/0x34ca`）：跨玩家 3v3 赛季状态、纯排行与他人战报流，
  缺赛季/匹配/积分奖励/购买价格配表且 `role_info` teamPk 字段与
  `0x27b0/0x27b1/0x27b2`/同 owner 写接口未实现；按 M54 A3 切片 18 取证冻结并
  登记于 `M54_CLOSURE_SCOPE.md` §6，不写空 handler。
- A3b `PM_ExtremeFightManager` 极限挑战 7 条与 `PM_EndlessTowerManager` 无尽之塔
  10 条：前者入口可达且有 `exchapter`/`exchapterreward`，但依赖双人组队/镜像与
  双榜排行且缺赛季周期、次数价格、镜像刷新、助战奖励池和排行发奖状态；后者无
  任何 `functions`/`courtmoudle` 条目与配表，`initConfig` 空实现，全服累计/
  排行/商店/增益/次数均靠协议下发；按 M54 A3 切片 19 取证冻结并登记于
  `M54_CLOSURE_SCOPE.md` §6，不写空 handler。
- A3b `PM_LayerKingRaceInterface` 余量 7 条（`0x3483/0x3487/0x3489/0x348d/
  0x348f/0x3491/0x3498`）：原 UI `createEntryDialog` 返回 0，跨服周赛缺赛程/
  赛区/分组/晋级榜/竞猜赔率/邮件奖励配置且 `xml/race` 与规则 208 矛盾，无本地
  赛季/报名/竞猜/对阵/发奖状态；按 M54 A3 切片 20 取证冻结并登记于
  `M54_CLOSURE_SCOPE.md` §6，不写空 handler。

- `cs_home_up_stage 0x5145`：唯一调用点 `PM_LayerHomeLandBook::onLevelUpClick`，面板只由
  `PM_LayerHomeMainStruct::onWorkBookClick` 打开，struct 只在
  `PM_LayerHomeLandBook::onCloseClick` / `toGoHome` 创建；`PM_LayerHome::initFunctions`
  无 401 绑定，主城 UI 树无 401/家园节点（仅种植园建筑）。证据见 `M33_HOME_TASK_CIRRUS.md` §6。
- 110 联系GM：角色信息原面板无可见 GM 入口；CCB 有 `onConnectGM`/`new_btn_gm01.png`，
  但按钮上层 `CCNode visible=0`，重叠位置 ThemeBoss 菜单接管点击只发 `0x4859`；
  新聊天面板无 GM/反馈 tab，旧 `TK_LayerChatList` 屏外 (1552,771)；日志无
  `0x2794/0x2796` 与 `feedback` 写入。证据见 `M32_FEEDBACK.md` §4。
- M36 王者争霸：`createEntryDialog` 返回 0，赛场菜单无 KingRace 项；只保留协议/持久化断言。
- M40 StoneWar：加载阶段 `0x2A95→0x2A96` 正常，原 UI 列表滚动到符石争夺时客户端在
  `PM_NodeEntranceIndexUnit::checkWarning` 独立 SIGSEGV（未点击行）。
- 109 商店 `cs_shop_family_limit_*` 与 `0x29EC` 无原 UI 按钮调用点，由协议/持久化断言覆盖。

**B7 arm64 原 UI 已验**：M33 家园任务大厅/悬赏/`0x514D` 状态机/魔藤战斗生产领奖/兑换、
M30 合成炉全部子面板（随机/72专场/批量/mega/mirror/升星石/阵型/训练师Z/超精灵/涅槃）、
M35 查看他人、M34 成就、M15 签到、M29 分解炉、M31 膜拜、M37–M45 等；完整清单与截图
索引见 `ARM64_CHECKLIST.md`。截图在 `artifacts/`（**永不提交**）。

---

## 2. 基线命令（动手前、提交前都要跑）

```bash
cd /Users/zhaoshitao/pi-cwd/20261023/pkq/server
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure

# 协议切片：临时端口 + 临时 DB，同一库用两个不同账号各跑一遍；两个脚本都拒绝 12381
python3 tools/vertical_slice.py 12382 vs1
python3 tools/vertical_slice.py 12382 vs2

# 持久化切片（按脚本 --help 启动临时服务；不要指向 12381 原库）
python3 tools/persistence_check.py --port 12388 --db /tmp/pkq_pc.db --binary build/pkq-server
python3 tools/stub_report.py --no-log
```

- schema 只允许递增迁移，旧库 fixture 必须验证；禁止把“删库重来”当迁移方案。
- 新表/新列同一提交必须带迁移步骤、断言、`M7_PERSISTENCE.md` 表格行。
- 详细模块规格见 §3；格式与代码约定见 `AGENTS.md`。

---

## 3. 文档地图

| 文件 | 用途 |
|---|---|
| `HANDOFF.md`（本文） | 唯一入口：现状、基线、环境、文档索引、维护规则 |
| `PLAN_B.md` | 路线图与当前收口状态（历史流水已合并删除） |
| `ARM64_CHECKLIST.md` | 原 UI 验收清单、记录与不可达证据索引（唯一验收台账） |
| `M7_PERSISTENCE.md` | 持久化规格：schema 表、断言矩阵、纪律（唯一权威） |
| `M*.md` | 各模块协议规格与验收记录，见下方索引；改对应模块前先读 |
| `CLIENT_HARNESS.md` | arm64 模拟器、frida、so 补丁、联调工具 |
| `PROTOCOL_REAL.md` | 反编译出的真实帧布局与字段顺序（历史追加证据） |
| `ARCHITECTURE.md` / `MVP.md` / `ECONOMY.md` / `UPGRADE_COST.md` | 早期架构/玩法/数值设计说明 |
| `NEXT_STEP.md` | 索引占位；历史流水账已移除，证据以模块文档与 git 历史为准 |
| `protocol.yaml` | 全量协议条目（只 grep，不整读） |

模块规格快速索引：

- 基础：`M7_PERSISTENCE.md`、`M8_DUNGEONS.md`、`M9_ECONOMY.md`、`M10_MAIL.md`、
  `M11_DOJANG.md`、`M12_GUIDE.md`、`M13_ARENA.md`、`M14_NANM_BUFF.md`、
  `M15_DSIGN.md`、`M15_LEGACY_SIGN.md`、`M16_TASK.md`、`M17_POKEDEX.md`、
  `M18_GROWTH.md`、`M19_TRANSMIGRATION.md`、`M20_GERBOOK.md`
- 自建玩法：`M21_HOMELAND.md`、`M22_HOMELAND_FARM.md`、`M23_DRAGON.md`、
  `M24_GUILD_PLANE.md`、`M25_CHAT.md`、`M26_RANK.md`
- 商店/养成：`M27_GACHA.md`、`M28_SHOP_FULL.md`、`M29_DECOMPOSE.md`、
  `M30_COMBINE.md`、`M31_WORSHIP.md`、`M32_FEEDBACK.md`、`M33_HOME_TASK_CIRRUS.md`
- 后期切片：`M34_ACHIEVEMENT.md`、`M35_VIEW_OTHER.md`、`M36_KINGRACE_BASIC.md`、
  `M37_GUILD_MEMBER_POWER.md`、`M38_GUILD_MANAGEMENT.md`、
  `M39_GUILD_APPLY_SEARCH_LOG.md`、`M40_STONEWAR_INFO.md`、`M41_ITEM_EQUIP.md`、
  `M42_FRIEND_ADD_LIST.md`、`M43_FRIEND_EXPLORE.md`、
  `M44_TITLEBOSS_DISCOUNT_TICKET_INFO.md`、`M45_PUNCH_INFO.md`、`M46_BATTLE_SKILL_RESEARCH.md`、`M47_TEAM_SHADOW.md`、`M48_TRAINER_PROF.md`、`M51_ITEM_SELL.md`、`M52_TASK_COUNTERS.md`、`M53_HOMEBOSS.md`、`M54_CLOSURE_SCOPE.md`

---

## 4. 环境与工具

```bash
export PATH="$HOME/android-sdk/platform-tools:$HOME/android-sdk/emulator:$PATH"
/Users/zhaoshitao/pkq-venv/bin/python3   # frida 16.x；不要用系统 python 跑 frida
```

- 模拟器：`emulator-5554`；必要时用
  `emulator -avd pkq -writable-system -no-snapshot -no-boot-anim -gpu swiftshader_indirect &`
  （软件渲染）。
- 真机工具：`tools/frida_ui_text.py --depth 14 --nodes` 查 UI 树与 `tap=` 坐标；
  `tools/coords.json` 存实测坐标；`bash tools/m5_launch.sh` 冷启动（判据
  `M5 PASS (error get=0)`）；`build/libgame_fix28.so` 是本地补丁库，**不提交**。
- 当前恢复状态（2026-12-22）：原 12381 服务仍为旧二进制，使用 `/tmp/pkq_b7.db`（日志
  `[db] schema at version 52 (was 52)`）；新二进制打开会递增迁移到 v54。测试请用
  临时端口/临时库副本，不要写原库。`adb reverse --list` 应含
  80/11010/12380/12381。**注意：原 12381 服务的 HTTP 端口 12380 也接受 framed 流量，
  切片测试必须避开 12380/12381，改用独立高端口（如 12392）和 fresh DB。**
- `tools/frida_ui_text.py` 只遍历 running scene 可达树；隐藏 `CCNode` 的子菜单不显示但可能
  仍被 touches 命中，因此**入口可达性必须以节点 `fn` 与 `visible` 链判定**，不能把坐标点击
  有其他反应当成入口可达。

---

## 5. 最贵的坑

1. **协议布局先反编译再实现**：`reverse/code/readable/` 与 `protocol.yaml` 只作索引，
   `protocol.yaml` 的字段类型不完全可信；`Read*/Write*` 顺序才是权威。
2. **回包与推送时序**：面板重绘依赖的帧通常要在应答前 pre-push；`0x2984` / `sc_item_bag`
   会清空客户端 `ItemData`，新堆用 `0x2975`、已有堆用 `0x2976`，拆份物品需全量刷新。
3. **战斗结算兵表不能空**（`WriteStructDatas`），否则客户端 `loadArmy` 解引用空指针。
4. **任务/成就状态**：`sc_task_get_info` 复用六类缓存；`0x4E8C` 只推变化并注意去重，
   避免成就完成动画重复播放。
5. **字段错位比缺帧更隐蔽**：`sc_role_info` 第 55 字段是转生等级不是竞技场排名；
   精灵记录 78 字节/16 字段；奖励精灵行线序 `(level, star, typeID)`。
6. **原 UI 入口检查**：先看 `frida_ui_text.py --nodes`；不可达时保存隐藏链/回调地址与截图，
   按 L2 口径如实降级，不伪造原面板。
7. **真机环境**：改过服务端必须 `pkill` 重启并冷启动客户端；SDK 红包原生浮层会盖住按钮；
   光球助手浮标会挡点击；坐标必须从节点输出 `tap=` 取。

---

## 6. 下一步与维护规则

1. B8 剩余 899 条协议桩只登记，不批量实施；需要新模块时按“入口确认 → 协议/持久化断言 →
   arm64 原 UI 验收 → 文档同步”的流程，一次一个可交付并单独提交。
2. 入口不可达先做反编译调用链 + UI 树证据，写入 `ARM64_CHECKLIST.md` 与对应模块文档，
   不宣称通过。
3. 提交格式：英文 Conventional Commits，标题祈使句 ≤72 字符，空行后 `-` 列表总结。
   永不提交 `data/pkq.db`、`build/libgame_fix28.so`、`artifacts/**`、`.DS_Store`。
4. 验收截图/临时日志放 `artifacts/` 或 `/tmp`，不入库；文档只保留结论与索引。
5. 新状态写入本文 §1 与 `ARM64_CHECKLIST.md` / 模块规格；不要再新增多个 HANDOFF/流水账。
