# M54 最小闭环冻结清单（A 口径）

> 目标：在进入服务器/客户端代码整理前，把“主流程可进入的养成 + 核心战斗 + 经济闭环”
> 全部做成真实协议、真实状态与持久化断言；其它活动/跨服/排行长尾只登记，不阻塞冻结。
> 基线（当前）：schema **v86**，`vertical_slice` **584 PASS**（含整理期 8 条已审计命令回归补齐），`persistence_check` **550 PASS**（含整理期 phase 141 覆盖补齐 7 条）,
> `stub_report --no-log` **401 implemented / 855 stubs**。
>
> 说明：`callers` 来自 `reverse/code/readable/<owner>/<name>.c` 的静态调用数量，
> 只表示客户端调用点数量，不代表入口一定可达；逐条开工仍需按既有流程做反编译与入口确认。

## 0. 冻结规则

1. 本文列出的 A 口径项全绿后，冻结新增协议实现；之后只做 bugfix、回归和整理。
2. 每条 A 项必须有：真实 handler（不能落到 generated stub）、状态码/线序证据、
   `vertical_slice.py` 断言、`persistence_check.py` 阶段断言与 SIGKILL 保留（有状态变更时）。
3. 明确不可达、已由客户端阻塞或属于纯活动/跨服/排行的项，记录证据后移入“延期”；
   不为凑 `stub_report` 数字批量写空 handler。
4. 工作量单位：一个“切片” = 取证 + 实现 + 单测/持久化 + 文档 + 独立提交；
   1 个切片约 0.5–1.5 人日（复杂模式 2–3 人日）。

## 1. A1：装备/物品收尾（0 条剩余桩）

范围：`ItemManager`、`PM_ZEquipManager`、`PM_ExcluEquipManager`、
`PM_FormationEquipManager`、`PM_AlphaGerManager`。

先做分类：
- **A1-core**：仍被当前主流程/养成面板调用的装备协议；逐条实现。
- **A1-dead/待证**：切片 27 已对 `0x2987 cs_item_compound`、`0x298d cs_item_use_info`
  完成反编译/配表/入口取证并冻结，移入 §6 延期清单；切片 29 已对
  `0x48b5 cs_alphaGer_level_up`（callers=0，无请求构造点，应答仅写未消费字段）
  完成取证并冻结，同样移入 §6；均不写空 handler。
- **A1-optional**：`PM_ExcluEquipManager`、`PM_FormationEquipManager`
  等按入口证据排序；其中 FormationEquip 3 条已由切片 26 完成，Alpha 15 条单独一组
  （切片 28 已完成精灵侧 bagList/attr/up_fight/down_fight 4 条，切片 29 冻结
  level_up 1 条，切片 30 已完成精灵巨化经验 enormous_exp 1 条，切片 31 已完成
  AlphaEquip bagList 1 条，切片 32 已完成 AlphaEquip inlay_diamond 1 条，切片 33 已完成
  AlphaEquip up_equip 1 条，切片 34 已完成 AlphaEquip diamond_reinforce_cost 1 条，切片 35 已完成 AlphaEquip reinforce_diamond 1 条，切片 36 已完成 AlphaEquip alphaRank/alphaRankUp 2 条，切片 37 已完成 AlphaEquip down_equip_pos 1 条，切片 38 已完成 AlphaEquip spirit 1 条，A1 已无剩余桩；
  Plane 装备加载已由切片 22 完成）。

已完成：`0x2990 cs_item_auto_up_equip`（切片 18，`0x2990 → 0x2991`，无 schema 改动；
见 `M41_ITEM_EQUIP.md` §23）；`0x29a2 cs_item_x_get`（切片 19，`0x29a2 → 0x29a3`，
无 schema 改动；见 `M41_ITEM_EQUIP.md` §24）；`0x5462 cs_diamond_combine`（切片 20，`0x5462 → 0x5463`，无 schema 改动；见 `M41_ITEM_EQUIP.md` §25）；`0x5471 cs_diamond_batch_combine`（切片 21，`0x5471 → 0x5472`，无 schema 改动；见 `M41_ITEM_EQUIP.md` §26）；`0x5b09 cs_plane_item_equip`（切片 22，`0x5b09 → 0x5b0a`，无 schema 改动；见 `M41_ITEM_EQUIP.md` §27）；`0x27a0 cs_exclue_equip_flag` 与 `0x2985 cs_exclue_equip_levelup`（切片 23，`0x27a0 → 0x27a1`、`0x2985 → 0x2986`，无 schema 改动；见 `M41_ITEM_EQUIP.md` §28）；`0x2af9 cs_daily_get_list` 与 `0x2afd cs_daily_draw`（切片 24，`0x2af9 → 0x2afa`、`0x2afd → 0x2afe`，schema v69 新增 `role.daily_reward_claimed_day/daily_reward_generic_id/daily_reward_title_mask`；见 `M41_ITEM_EQUIP.md` §29）；`0x29c0 cs_zequip_advance`、`0x29c2 cs_zequip_refine_attr`、`0x29c4 cs_zequip_refine`、`0x29c5 cs_zequip_confirm_attr`（切片 25，`0x29c0 → 0x29c1`、`0x29c2/0x29c4 → 0x29c3`、`0x29c5 → 0x29c6`，schema v70 新增 `item_z_attr`/`item_z_refine` 两表；见 `M41_ITEM_EQUIP.md` §30）；`0x46b7 cs_formationequip_refine_attr`、`0x46b9 cs_formationequip_refine`、`0x46ba cs_formationequip_confirm_attr`（切片 26，`0x46b7/0x46b9 → 0x46b8`、`0x46ba → 0x46bb`，schema v71 新增 `item_formation_attr`/`item_formation_refine` 两表；见 `M41_ITEM_EQUIP.md` §31）；切片 27 完成 `0x2987 cs_item_compound` / `0x298d cs_item_use_info` 取证冻结并移入 §6（无 handler/schema 改动；见 `M41_ITEM_EQUIP.md` §32）；`0x48a9 cs_alphaGer_bagList`、`0x48ad cs_alphaGer_attr`、`0x48b1 cs_alphaGer_up_fight`、`0x48b3 cs_alphaGer_down_fight`（切片 28，`0x48a9 → 0x48ab`、`0x48ad → 0x48ae`、`0x48b1 → 0x48b2`、`0x48b3 → 0x48b4`，无 schema 改动，复用 `role_formation`；见 `M41_ITEM_EQUIP.md` §33）；切片 29 完成 `0x48b5 cs_alphaGer_level_up` 取证冻结并移入 §6（callers=0、无请求入口、应答无状态效果，无 handler/schema 改动；见 `M41_ITEM_EQUIP.md` §34）；`0x48c7 cs_alphaGer_up_enormous_exp`（切片 30，`0x48c7 → 0x48c8`，schema v72 在 `ger` 表新增 `enormous_exp/enormous_level/enormous_skin` 三列并做 v71→v72 条件 ADD COLUMN 迁移，成功 pre-push `0x48b0` 与道具数量帧；见 `M41_ITEM_EQUIP.md` §35）；`0x490d cs_alphaEquip_bagList`（切片 31，`0x490d → 0x4910` +3 例外，无 schema 改动，`ItemProto` 解析 `<Attribute>` 并在神装行输出属性、装备归属与空尾部；见 `M41_ITEM_EQUIP.md` §36）；`0x4913 cs_alphaEquip_inlay_diamond`（切片 32，`0x4913 → 0x4914`，schema v73 新增 `item_alpha_diamond` 表并解析 `xml/diamond_choose`，校验神装/槽位 `0x2d..0x2f`/芯片类型后续镶嵌、替换与移槽，`0x4910` 输出真实芯片并让已镶芯片继承装备 gerID/pos；见 `M41_ITEM_EQUIP.md` §37）；`0x4915 cs_alphaEquip_up_equip`（切片 33，`0x4915 → 0x4916`，无 schema 改动，复用 `item_equip`，校验 8 星模板与 Type 125..130 槽 `0x27..0x2c`/139 槽 `0x30..0x32`/142 槽 `0x36..0x41`，支持换槽/替换并拒绝未建模的 mode 2 与保存失败回滚；见 `M41_ITEM_EQUIP.md` §38）；`0x4917 cs_alphaEquip_diamond_reinforce_cost`（切片 34，`0x4917 → 0x491a`，无 schema 改动，解析 `xml/item/diamond_quality` 并以 `quality_id*10*level` 输出材料 21225、五档星级 2/3/4/5/7 与 1..9 级确定性消耗，只读不写库；见 `M41_ITEM_EQUIP.md` §39）；`0x491b cs_alphaEquip_reinforce_diamond`（切片 35，`0x491b → 0x491c`，无 schema 改动，失败仅回 `{u8 status,u64 diamondUID}`、成功附 `{u16 level,两段属性列表}`，校验 Type 131..136 与 10 级封顶，按 `quality_id*10*level` 扣 21225、`PushItemCounts` 预推并快照回滚；见 `M41_ITEM_EQUIP.md` §40）；`0x491e cs_alphaEquip_alphaRank`（切片 36，`0x491e → 0x491f`，无 schema 改动，查询下一阶属性/材料 32185/成本 `10*(rank+1)`；见 `M41_ITEM_EQUIP.md` §41）；`0x4920 cs_alphaEquip_alphaRankUp`（切片 36，`0x4920 → 0x4921`，schema v74 新增 `item_alpha_rank` 表，校验至多 4 个卷轴选材并 roll 成功率，成功升阶并持久化 rank/属性；见 `M41_ITEM_EQUIP.md` §41）；`0x4922 cs_alphaEquip_down_equip_pos`（切片 37，`0x4922 → 0x4923`，无 schema 改动，复用 `item_equip`，校验本人 8 星精灵与 mode 1 后清匹配装备并回显，失败仅回 status；见 `M41_ITEM_EQUIP.md` §42）；切片 38 已完成 `0x4925 cs_alphaEquip_spirit`（`0x4925 → 0x4926`，schema v75 新增 `item_alpha_soul` 表，解析 `alphaequip_soul_information` 并按品质/类型推导精魄属性，消耗 42001..42012 材料洗灵、持久化精魄并让 `0x4910` 输出真实精魄与属性；见 `M41_ITEM_EQUIP.md` §43）。

估算：A1-core 约 20–25 条有效命令，**7–10 个切片 / 5–8 人日**；
若 Alpha 装备全量纳入同一阶段，再增加 **4–6 个切片 / 4–6 人日**。

## 2. A2：精灵与角色养成收尾（已收尾：皮肤闭环落地，2 条死入口取证冻结）

范围：`TK_GerManager`、`PM_RaiseManager`、`PM_BroodManager`、
`PM_BalanceTrainerManager`、`PM_NewTeamManager`；`role_misc`
（标题/皮肤等，按主流程入口取舍）。

优先组：
1. ~~**精灵阶位链**~~：`0x35fd cs_pinkger_branch_up_rank` 已落地（切片 8；见 `M18_GROWTH.md` §4.11）。
2. ~~**魂装**~~：`0x60ed soulEquip_extra_z_attr` 已落地（切片 7）；`Proto_soulEquip`
   的融合/洗练/重铸/萃取等 `0x60e1/0x60e3/0x60e5/0x60e7/0x60e9/0x60eb/0x60ef`
   已冻结（切片 9；缺词条数值/概率/产物/次数配表与成本服务端表，见 `M18_GROWTH.md` §4.12 与 §6）。
3. ~~**培养 `petRaise` 15 条**~~：`0x571d..0x5747` 已落地（切片 12；`xml/pet/*`
   9 张配表、场景/精灵/冒险/排名/进化全部接入，schema v80；见
   `M18_GROWTH.md` §4.15）。
4. ~~**训练师培育/平衡训练师**~~：`PM_BroodManager` 已完成（切片 10：`0x41a1/0x41a6/0x41a8/0x41aa` 饲育产蛋/孵化）；`PM_BalanceTrainerManager` 已完成（切片 11：`0x54d8/0x54da` 协调训练师）。
5. ~~**外观/队伍 Tag**~~：`PM_NewTeamManager` 的 5 条已落地（切片 13；
   `M18_GROWTH.md` §4.16）；`0x28f6` 属 `TK_GerManager::cs_ger_set_body`
   （callers=0）已取证冻结，同 id 实际线序属 `PM_GerSkinManager::cs_ger_skin_select`
   （u64+u32，入口 `PM_LayerGerSkin::onButtonClick1`）；`0x2900` 同时被
   `PM_GerSkinManager::cs_ger_skin_unlock` 复用，与已实现的
   `cs_ger_up_intelligence 0x2900` 冲突，均记录于 §6。
6. ~~**精灵皮肤**~~：`PM_GerSkinManager` 的 `0x28bc cs_ger_skin_list` /
   `0x28f6 cs_ger_skin_select` 与 `cs_item_use` Type-19 皮肤物品解锁 +
   `0x28d1 sc_ger_skin_unlock` 推送已落地（切片 14，schema v82；配表
   `SuperGer_Skin`/`SuperGer_Skin_2`/`gertype_remap` 834，见 `M18_GROWTH.md`
   §4.17）。

已完成：切片 1 `0x28f8 cs_ger_second_up_rank`（`0x28f8 → 0x28f9`，无 schema 改动；
解析 `xml/ger_rank_second` 的 7001/7002/7003 三族按 `spconst` 与品质 20..23/25..28
取 `coin`+`gerconstnum`，q24 留给 `cs_ger_second_transmigration`；请求
`{u64 gerUID,u16 foodCount,foodCount×u64 foodUID}`，成功回 `{u8 1,u64 gerUID}`、
失败仅 `{u8 2}`，校验主表普通模板、金币、材料数与同星非闪光品质 0 本体/不在主阵/
不重复/非自身/非缺失，扣金币、目标品质+1、删材料行并快照回滚，保存成功推货币 +
逐只 `0x28be` + 战力任务；见 `M18_GROWTH.md` §4.4）；切片 2 `0x28fc cs_ger_second_transmigration`
（`0x28fc → 0x28fd`，无 schema 改动；解析 `xml/ger_rank_god` 40 条 `<ger id>` 行并把
`rank_god1/rank_saint1` 收入 `GerProto`，请求 `{u64 gerUID}`、成功仅 `{u8 1}` 失败仅
`{u8 2}`，校验主表普通 `sub_star=0` 目标 `star=24` 取 `rankgod1` / `star=29` 取
`ranksaint1` 对应材料组且背包足够，扣料并 `star+1`、不改金币、快照回滚保存失败，
成功推 `PushItemCounts` 与战力任务；见 `M18_GROWTH.md` §4.5）；切片 3 `0x28fa cs_ger_batch_uprank`
（`0x28fa → 0x28fb`，无 schema 改动；解析 `xml/ger_rank` 的 star 1..7×quality 0..30
行到 `GerRankCostProto{coin,item_cost}`，请求 `{u64 gerUID,u16 materialCount,
materialCount×u64 materialUID}`、成功回 `{u8 1,u64 gerUID}` 失败仅 `{u8 2}`，
校验目标主表普通 `sub_star=0` 且品质 <20 非 9/19、`new_quality<=十位+9`，材料
同 gestar 非闪光/神格/幻影 `sub_star=0`、品质 0、`level<=1`、非自身/重复/主阵，
按所跨品质累加 `coin` 与 `itemcost` 扣 `role.gold`+20071 星之砂，快照回滚保存失败，
成功目标 `star` 更新、删材料行并推货币/道具数量/逐只 `0x28be`/战力任务；
见 `M18_GROWTH.md` §4.6）；切片 4 `0x35e9 cs_pinkger_up_rank`（`0x35e9 → 0x35ea`，无 schema 改动；解析 `xml/superger_rank` 的 270 条非空 `<gerrank gerid rank>` 行到 `GerSuperRankCostProto{rewards}`，并按 `(gerid<<8)|rank` 查询 `rewardtype 1` 金币 20007/道具栈与 `rewardtype 2` 同树闪光本体需求；解析 TSV `xml/ger_evolution/evolution_more` 两行到分支树阈值。请求 `{u64 gerUID,u16 foodCount,foodCount×u64 foodUID}`，成功回 `{u8 1,u64 gerUID}` 失败仅 `{u8 2}`；校验目标为 `sub_star!=0` 闪光精灵且有成本行、食物数等于 rewardtype 2 总数且不超过 64，食物非 0/自身/重复/主阵/幻影且 `level<601`、逐槽 `food->star >= reward.rank`、非分支树需同 `type_id` 而分支树按 `evolution_more` 同树阈值判定；金币与道具栈足够后消耗、目标 `star+1`、删食物行并整份 `Role` 快照回滚，成功推货币、消耗道具数、逐只 `0x28be` 与战力任务；见 `M18_GROWTH.md` §4.7）；切片 5 `0x47e7 cs_ger2_exchange`（`0x47e7 → 0x47e8`，无 schema 改动；新增 `Catalog::IsSuperGerExchangeTarget` 校验目标为 `supergeneral.super_star==1` 且非 37350，基础目标恒可、分支目标按 `evolution_more` 对源当前品质设阈值；请求 `{u64 gerUID,u32 targetType}`、成功仅 `{u8 1}` 失败仅 `{u8 2}`，源须本人主表 37350 且不在主阵/家园怪物/家园环绕物，原地改型保留星/级/经验并推 `0x28EA` 刷新；见 `M18_GROWTH.md` §4.8）；切片 6 `0x533a/0x5335/0x5337 cs_crystal_*`（`0x533a → 0x533b`、`0x5335 → 0x5336`、`0x5337 → 0x5338`，schema v76 新增幂等 `ger_crystal(role_id,ger_id,crystal_type,crystal_rank,crystal_level,level_exp,rank_exp)` 表并按 `GerCrystalState` 默认 rank1/level1 无行；解析 `xml/crystal` 12 类型×7 rank 到 `GerCrystalProto` 与 `GerProto.is_physics`，info 校验 `star>6` 且 `level>=200` 并按 11 槽前缀回 `{status,gerUID,physicsFlag,count,rows}`；uplevel 以金币购买 levelExp、公式按 `ExpSum/lmax` 计算并封顶；uprank 以物品 32024 按 `RankCost` 购买 rankExp 升至 7；三条整份 `Role` 快照回滚，成功持久化并推送货币/道具计数；见 `M18_GROWTH.md` §4.9）；切片 7 `0x60ed cs_soulEquip_extra_z_attr`（`0x60ed → 0x60ee`，schema v77 新增幂等 `item_soul_attr(role_id,item_id,slot,attr_type,attr_value)` 表并按六槽数组持久化 Type 115..118 灵源装备词条；解析 `xml/soulequip_book` 确认四类灵源装备及其 19 本词条书许可；请求 `{u64 targetID,u8 src}`、应答 `{u8 src,u64 targetID,u16 count,count×{u8 slot,u8 serverAttr,u32 value}}`，`src=1` 校验本人精灵或训练师 1000，`src=2` 走世界排行来源，聚合训练师 111..114 槽已装灵源装备词条并按服务端属性 id 求和，背包/非灵源槽不计入；未知/非法回显空行，畸形包回 `{0,0,0}`，只读不推库；见 `M18_GROWTH.md` §4.10）；切片 8 `0x35fd cs_pinkger_branch_up_rank`（`0x35fd → 0x35fe`，无 schema 改动；`Catalog::IsSuperGerRankBranchUpTarget` 按 `evolution_more` 的 `gerTypeID1` 精确匹配分支表与 `rank==target->star`，允许自分支与目标分支；请求 `{u64 gerUID,u16 branchTypeID,u16 foodCount,foodCount×u64 foodUID}`、成功回 `{u8 1,u64 oldUID,u64 newUID}` 失败仅 `{u8 2}`，沿用 `xml/superger_rank` 的 `rewardtype 1` 金币 20007/道具栈与 `rewardtype 2` 同树食物/数量/等级<601/非主阵/非重复规则，并拒绝家园守护或环绕物；成功扣齐后复制旧目标等级/经验等字段到新 uid 的 `star+1` 分支模板、删旧目标与食物，`Repository::SaveRoleReplacingGer` 在同一保存事务内把主阵/幻影/奖章/水晶引用迁到新 uid 并清旧装备，失败前整份 `Role` 快照回滚，成功后 pre-push `0x28EA`/`0x28AC`（清装备时再 `0x2984`）并推货币/道具数/逐只 `0x28BE`/战力任务；见 `M18_GROWTH.md` §4.11）；切片 9 完成 `Proto_soulEquip` 融合/洗练/重铸/萃取 7 条取证冻结（无 handler/schema 改动；见 `M18_GROWTH.md` §4.12）；切片 10 `0x41a1/0x41a6/0x41a8/0x41aa cs_trainerRear_*` 饲育链（`0x41a1 → 0x41a2`、`0x41a3 → 0x41a4`（重写 B3 占位）、`0x41a6 → 0x41a7`、`0x41a8 → 0x41a9`、`0x41aa → 0x41ab`，schema v78 新增幂等 `role_brood` 保存每席配方快照/完成时间/总时长；解析 `xml/item/egg_cultivate` 的 21 条产蛋配方（父母星级→分钟与蛋随机池）与 21 条蛋孵化时长，`BroodSeatCapacity` 按 `xml/item/trainer_career` 饲育等级开 0/2/3/4/6/8 席；产蛋校验双亲资质 0、非经验卡/闪光/主阵/幻影/家园并消耗双亲、`0x41a8` 成熟按池发蛋并 `PushItems`；孵蛋校验蛋库存并消耗、成熟按星级池产出资质 0 新精灵并 `0x28EA`；`0x41aa` 加速按 5 钻石/分钟扣 `role.diamond` 并推货币；整份 `Role` 快照回滚 + 同事务 `SaveBrood`；见 `M18_GROWTH.md` §4.13）；切片 11 `0x54d8/0x54da cs_balancetrainer_*` 协调训练师（`0x54d8 → 0x54d9`、`0x54da → 0x54db`，schema v79 新增幂等 `role_balance_trainer(role_id,ger_type,position_id,level,exp)` + v78→v79 迁移；解析 `xml/profession_coordination` 的 `position_to_ger`/`position_level`/`ger_exp`/`item_exp` 四张 TSV 与 `xml/general`+`supergeneral` 的 `gerimportance`，`info` 下发 57 模板 × 5 部位（`u32 position, level, level_max, exp, next_level_exp, PM_RewardInfo, u8 attrType(37..42), u64 attrValue`）；`levelup` 材料校验 7★ importance≤70 品质 0 level≤1 非主阵/幻影/重复精灵，按 `ger_exp` 累加并沿用客户端 `getNewLevelByAddExp` 跨级/block cap 截断，空材料仅在阶 cap 消耗对应 33109..33114 突破石升阶；成功回显 `{u32 1,u32 gerTypeID,u32 positionID,PM_BT_BalanceGer}`，失败仅 `{u32 status}`；整份 `Role` 快照回滚 + 同事务 `SaveBalanceTrainer`，推 `0x28be` 删材料与道具计数；见 `M18_GROWTH.md` §4.14；切片 12 `0x571d..0x5747` 精灵养成 15 条（15 组非连续映射 `0x571d→0x5722/0x5723→0x5724/0x5725→0x5726/0x5727→0x5728/0x5729→0x572a/0x572b→0x572c/0x572d→0x572e/0x572f→0x5732/0x5733→0x5736/0x5737→0x5739/0x573a→0x573b/0x573c→0x573d/0x5743→0x5744/0x5745→0x5746/0x5747→0x5748`，schema v80 新增幂等 `role_pet_raise(role_id,end_time,adv_total,evolved_count,current_scene,current_pet)`、`role_pet_raise_scene(role_id,scene_id,unlocked,status,adv_status,adv_map,adv_pet,adv_end,adv_cost,adv_free)`、`role_pet_raise_pet(role_id,pet_uid,ger_id,level,growth,satiety,satiety_end,feed_count,quality,obtained_at,attr1..attr5,scene_id,scene_slot)` + v79→v80 迁移；解析 `xml/pet/` 9 张 TSV（`pet_ger`/`pet_ger_exp`/`pet_ger_map`/`pet_ger_eat`/`pet_ger_effect`/`pet_ger_uprank`/`pet_ger_unlock_ground`/`pet_ger_raise_reward`/`pet_ger_rank_reward`），支持领宠/放生/喂养（经验果成长、属性果随机属性、effect 成长或饱食度间隔%，32129 每次 500 成长）/进化（3 条中文条件、quality+1、五属性加成、evolved_count+1）/冒险与领奖（map_id×3600s、金币/蛋/果实/成长、adv_total 累计）/场景终局结算（积分 Σgrowth/10 查奖励表并清场）/解锁场地（4/8/12 次进化）/切换当前精灵/排名与图鉴面板；所有变更整份 `Role` 快照回滚 + 同事务 `SavePetRaise`，推道具/货币帧；见 `M18_GROWTH.md` §4.15）；切片 13 `0x28c0/0x28c2/0x28c4/0x28c6/0x28cf cs_ger_*` 队伍标签/图标 5 条（5 组通用 `request+1`：`0x28c0→0x28c1/0x28c2→0x28c3/0x28c4→0x28c5/0x28c6→0x28c7/0x28cf→0x28d0`，schema v81 新增幂等四表 `role_team_tag_state`/`role_team_tag`/`role_team_tag_member`/`role_team_tag_entry` + v80→v81 迁移；修正 `protocol.yaml` 对 `0x28c4` 的错误单字节描述，按客户端 `cs_ger_set_tag` 反编译确认上传整份编队快照（主 8 席 + 副官 128 席 + 道具/奖章条目 + formationType），`0x28cf saved_tag` 回放同形快照（副官钻石计数恒为 u16 0）；`0x28c0 set_icon` 覆盖 tag→icon 映射并回空包；`0x28c2 buy_tag` 仅接受 `tag == max` 且 <10、扣本地闭环常量 100 钻石并推货币/消费任务；`0x28c6 change_tag` 重置编队/装备/奖章归属并按快照穿回后回 `{u8 status} + 上阵行 + 副官行 + u8 formation_type`；`WriteGerPosListPayload` 尾部追加 `now_tag/max_tag/iconCount+图标行`；所有变更整份 `Role` 快照回滚 + `SaveTeamTags` 同事务；见 `M18_GROWTH.md` §4.16）；切片 14 `0x28bc cs_ger_skin_list` / `0x28f6 cs_ger_skin_select` / `0x28d1 sc_ger_skin_unlock` + `cs_item_use` 皮肤解锁（`0x28bc → 0x28bd`、`0x28f6 → 0x28f7`；schema v82 在 `ger` 增加 `skin_id` 并新增幂等 `role_ger_skin` 表 + v81→v82 迁移；解析 `xml/SuperGer_Skin` 42 行、`xml/SuperGer_Skin_2` 39 行 `skinid→ger_id` 与 `xml/gertype_remap` functionid 834 的 34 条暗金映射；list 回 `{u64 gerUID,u16 skinCount+u32 ids,u16 stateCount+u32 states}`，select 成功回 `{u8 1,u64 gerUID,u32 skinID}`、失败仅 `{u8 2}`，`skinID=0` 回默认；Type-19 皮肤物品单次使用消耗并写 `role_ger_skin`、推 `0x28d1 {u32 skinID}`、回 `{u8 1,u64 uid,u32 count}`；整份 `Role` 快照回滚 + `SaveGerSkins` 同事务；见 `M18_GROWTH.md` §4.17）。

| cmd | 命令 | owner | callers |
|---|---|---|---:|
| `0x28c0` | `cs_ger_set_icon` | `PM_NewTeamManager` | 2 |
| `0x28c2` | `cs_ger_buy_tag` | `PM_NewTeamManager` | 1 |
| `0x28c4` | `cs_ger_set_tag` | `PM_NewTeamManager` | 4 |
| `0x28c6` | `cs_ger_change_tag` | `PM_NewTeamManager` | 2 |
| `0x28cf` | `cs_ger_saved_tag` | `PM_NewTeamManager` | 4 |
| `0x28f6` | `cs_ger_set_body` | `TK_GerManager` | 0 |

> 表中 `0x28c0..0x28cf` 五条已于切片 13 落地；`0x28f6` 已作为
> `TK_GerManager::cs_ger_set_body`（callers=0）取证冻结于 §6。

估算：核心 26 条左右，**12–16 个切片 / 8–12 人日**；
若 `petRaise` 与 Alpha 装备都按完整活动系统验收，额外 **1–2 周**。

## 3. A3：战斗补全

### A3a：技能/战斗引擎残留（M46）

必须清掉的已知缺口：
- `0x4D61` 真实触发源：type 17/21 万/亿伤害任务已接入战斗累计伤害与 schema v86
  `medal_progress`，未达标拒领、显示进度变化才推 0x4D61（`M18_GROWTH.md` §4.44、
  `M46_BATTLE_SKILL_RESEARCH.md` §8.36）；其余 21 条任务类型无对应服务端累计点，
  登记 §6 冻结；mirror/shadow 约束已按客户端分支落地（`M18_GROWTH.md` §4.45、
  `M46_BATTLE_SKILL_RESEARCH.md` §8.37：mirror=1 仅 shadow kind2 + 幻影队伍成员，
  mirage 主阵容 kind1、普通精灵 star 门槛）；组合战斗实际 buff 已复核并对齐（护甲/法抗减伤见 `M46_BATTLE_SKILL_RESEARCH.md` §8.38）；
- 升级/分解成本与 `skill5` 未覆盖语义（`skill5` 残留 1001/1002/1007/1009/
  1010/17348/27348 已于 M46c-18 补齐，见 `M18_GROWTH.md` §4.43；奖章
  升级/分解/销毁无客户端调用点，成本维持现状并冻结登记 §6）；
- 5% 无视无敌、诅咒未接管主动技能（5% 无视无敌与 37141/47139 修养生息、
  37139/47138 K.O 已于 M46c-17 补齐，见 `M18_GROWTH.md` §4.42；神之领域 9 变体与
  全神贯注闪避光环见 §4.47；诅咒主动技能重定向无官方证据，按冻结规则登记 §6）；
- 低优先幻影奖章面板 `0x4DBD`（`cs_mirage_gerlist` 已在 M47 实现；成员奖章
  子列表无 wire 字段，`extra=0` 即完整，已登记 §6 说明不另立协议）。

估算：**3–5 个切片 / 4–7 人日**。

### A3b：核心战斗模式

战斗相关剩余桩按 owner/名称关键词粗筛约 **424 条**（含排行/奖励/展示/活动子命令，
分组按 owner 去重）；A 口径只把**主流程可进入且会产生战斗结算**的模式纳入，
其余活动小游戏/纯排行展示/跨服移入延期。按 owner 分组盘点如下：

| 组 | owner / 模式 | 剩余桩 | 备注 |
|---|---|---:|---|
| 主线/副本/迷宫 | PM_CampaignManager, PM_DimensionSpaceManager, PM_EndlessTowerManager, PM_ExtremeFightManager, PM_GuideFightManager, PM_LayerDungeonUnit, PM_MMOCampaignManager, PM_MapHallsManager, PM_MatchManager, PM_SpecialTrainingManager, PM_TwinsManager, Proto_campDefense, Proto_maze | 97 | 需按入口/结算证据拆分核心与延期 |
| PVP/竞技/排行赛 | PM_3v3MatchInterface, PM_3v3ReportUnit, PM_AlubsManager, PM_DoubleBattleManager, PM_LastAlienWarDataManager, PM_LayerKingRaceInterface, PM_LeagueContestManager, PM_PVP8RanksManager, PM_PerfectRaceInterface, PM_ShadowPvpManager, PM_StoneWarData, PM_WorldKingInterface, PM_WorldPVP8RanksManager, PM_WorldRankMatchManager, TK_GroupData | 171 | 需按入口/结算证据拆分核心与延期 |
| 公会战/联盟玩法 | TK_UnionChapterData, TK_UnionWarDataManager | 17 | 需按入口/结算证据拆分核心与延期 |
| 活动/事件战斗 | PM_AdvBossMananger, PM_BountyManager, PM_CrossFogManager, PM_EatKingManager, PM_FarmerBattleManager, PM_FishingMatchManager, PM_FriendshipCompetitionManager, PM_GodSpBreakUpManager, PM_GoldenMinerManager, PM_LayerStoneWarFight, PM_PracticelandManager, PM_PuzzleManager, PM_ThemeBossManager, PM_ZoomMapManager, TK_NodeHuaRong | 144 | 需按入口/结算证据拆分核心与延期；`TK_NodeHuLao` 为旧活动残留，见下注 |
| 跨服/不可达/登记项 | PM_ConquestManager, PM_GalacticaManager | 37 | 跨服/卡拉狄加，A 口径延期（切片 58/59 已冻结登记 §6） |

> 注：`TK_NodeHuLao` 是客户端历史内部类名，`PM_LLTowerInterface`（type 202「铃铃塔」）仅是受 `getIsHulaoOnLine` 控制的旧限时活动入口，`function_rule` 无对应规则、当前服务端也无活动状态，属于当前《去吧皮卡丘》不可进入的残留，直接忽略。另一组内部类 `TK_LayerHuaRong` / `TK_NodeHuaRong` 对应 type 203 当前玩法「无尽深渊」（`function_rule` 705 与 `huarong_*` 配表），不按旧名「华容道」处理。

- **A3b 进展**：切片 59 已完成卡拉狄加（`xml/functions:120` type 707「卡拉狄加」、`xml/courtmoudle:65`，内部类 `PM_GalacticaManager`）18 条请求取证冻结（`0x3c8d info`/`0x3c8f sign`/`0x3c91 buy`/`0x3c9e war_base_info`/`0x3ca0 self`/`0x3ca2 mov`/`0x3ca4 attack`/`0x3ca9 dtl`/`0x3cab replay`/`0x3cad mov_stop`/`0x3cb2 talk`/`0x3cb3 get_talk`/`0x3cb5 get_rank`/`0x3cb9 reborn`/`0x3cbb unrequest`/`0x3cbd mov_in`/`0x3cbf use_plane_skill`/`0x3cc5 use_plane_laser`；跨服 10V10 匹配/双 10 人战场/资源舰，规则 `xml/function_rule:48`，`xml/item/galacticamine` 仅 14 终点 + 3 舰型贴图/速度，缺资源舰实例/得分/复活/奖励/赛季表，schema v86 无相关表，18 条保留 generated stub 并登记 §6；无代码/schema 改动，基线 577/543/401-855 不变，见 `M18_GROWTH.md` §4.70），叠加此前切片 58 已完成（`xml/functions:124` type 728「征服之岛」、`xml/courtmoudle:67`，内部类 `PM_ConquestManager`）19 条请求取证冻结（`0x53fd sign`/`0x53ff buy`/`0x5401 info`/`0x5403 unrequest`/`0x5406 war_base_info`/`0x5408 role_dtl`/`0x540a move`/`0x540c stop`/`0x540e centre_dtl`/`0x5410 attack`/`0x5412 centre_occupy`/`0x5414 reborn`/`0x5416 replay`/`0x541e self`/`0x5420 get_rank`/`0x5423 talk`/`0x5424 get_talk`/`0x5428 use_plane_skill`/`0x542e use_plane_laser`，应答 `0x53fe/0x5400/0x5402/0x5404/0x5407/0x5409/0x540b/0x540d/0x540f/0x5411/0x5413/0x5415/0x5417/0x541f/0x5421/0x5425/0x5427/0x5429/0x542f`；入口 `PM_LayerUnionPlaneSign::onConquestClick` 只发 `info+war_base_info`，战场依赖 10V10 跨服匹配与 `0x5418/0x542a..0x542d` 等推送，单服单账号无入口与状态源；`war_base_info/self/update_war` 是含玩家/据点/BOSS/炸弹数组的变量长结构，`protocol.yaml:1659-1830` 多处误记 `signed char`/漏数组/空激光请求，且 `0x5423→0x5427` 非 +1 未映射到 `ResponseCommandFor`，generated 19 条 stub 只写零、部分不读入参；配表仅 `xml/item/conquerisland` 7 据点美术、规则 728 文案、`email_system` 1138-1141 战报与 `item` 20040 荣誉货币，缺匹配/阵营/据点坐标/BOSS 数值/奖励赛季表，schema v86 无相关表，19 条保留 generated stub 并登记 §6；无代码/schema 改动，基线 577/543/401-855 不变，见 `M18_GROWTH.md` §4.69），叠加此前切片 57 已完成冒险 Boss 奖励信息（`xml/functions:90` type 303「冒险」，内部类 `PM_AbsolvedInterface`）1 条请求取证冻结（`0x27f3 cs_battle_get_boss_reward_info` → `0x27f4` 读 `u8 status,u8 skipped,u16 chapterId`，status 4/5/6 匹配当前章时改 `PM_NodeAbsolvedIland+0x288` 按钮状态；发送函数 `callers=[]` 全库零调用，`xml/chapter/boss_reward` 190 章/765 奖励已由 `0x27d9→0x27da` 下发 4/5/6、`0x27f1→0x27f2` 领取并落 `chapter_reward.boss_claimed`，`protocol.yaml:444-449` 记空应答且 generated 会发空体 `0x27f4`；1 条保留 generated stub 并登记 §6；另复核切片 56 记录的下一候选 `PM_DojangManager` 4 条已由 M11 全部落地、当前无桩；无代码/schema 改动，基线 577/543/401-855 不变，见 `M18_GROWTH.md` §4.68），叠加此前切片 56 已完成冒险（`xml/functions:90` type 303「冒险」，内部类 `PM_LayerDungeonUnit`）1 条请求取证冻结（`0x27e0 cs_battle_perfect_reward` → `0x27e1 sc_battlt_perfect_reward` 读 `u8 status`，status 1 调空函数 `showReward` + `PM_BattleInfo::setPerfect`；发送函数 `callers=[]` 且不在 CCB selector，`getPerfect` 零读取且 `0x27dc sc_battle_info` 已下发 `ChapterPerfect` 标志，配表无 perfect 条件/奖励，`protocol.yaml:4827-4831` 误记空请求/空应答，generated 空响应盲读；1 条保留 generated stub 并登记 §6；无代码/schema 改动，基线 577/543/401-855 不变，见 `M18_GROWTH.md` §4.67），叠加此前切片 55 已完成登录页演示战/新手引导（无 `xml/functions` 类型，内部类 `PM_GuideFightManager`）1 条请求取证冻结（`0x2722 cs_account_demo`，请求 u8/u8/u16 固定 `(1,0,0)`，期望 `0x2723` 为裸 `sc_fight_request` 回放，客户端覆写 `sc_fight+0x1c=0x17` 后进入 `PM_LayerDoubleBattle` 演示战；唯一发送点 `TK_LayerFirstLogin::toShowDemo` 仅由 `AnimationCompletedCallback` 调用，后者 `callers=[]` 且 `TK_LayerFirstLogin` 无 `setAnimationCompletedCallback` 注册、`+0x200` 从未赋值，当前构建不可达；配表仅 `trspecail`/`trspecail_character`/`ger_choice`，无任何演示战编成/动作脚本，`protocol.yaml:4062-4066` 只记 3 个请求字段且 `response_fields: []`，generated 空响应会被 `structDatas` 盲读；1 条保留 generated stub 并登记 §6；无代码/schema 改动，基线 577/543/401-855 不变，见 `M18_GROWTH.md` §4.66），叠加此前切片 54 已完成卡洛斯/巨龙遗迹/卡拉狄加/双子匹配准备室（`xml/functions:118-121` type 703/704/707/709，内部类 `PM_MatchManager`）2 条请求取证冻结（`0x5211 cs_match_room_ready`、`0x5213 cs_match_room_exit`，客户端期望应答 `0x520b/0x520e`，generated 的 `0x5212/0x5214` 未注册/与关闭推送冲突；房间由未收录的服务端推送 `0x520a sc_match_room_init` 建立，另有 `0x520b/0x520e/0x5214`，`protocol.yaml:5655-5669` 两行均误记应答 cmd 且 exit 漏成员数组；四模式均为跨服 5-10 人匹配，单服单账号无 `0x520a` 房间来源，schema v86 无房间/成员表，2 条保留 generated stub 并登记 §6；无代码/schema 改动，基线 577/543/401-855 不变，见 `M18_GROWTH.md` §4.65），叠加此前切片 53 已完成新世界/迷宫（`xml/functions:53` type 819「新世界」/`xml/courtmoudle:28` type 819「迷宫」，内部类 `PM_MMOCampaignManager`）5 条请求取证冻结（`0x4331 cs_mbattle_info`、`0x4335 cs_mbattle_move`、`0x4337 cs_mbattle_do`、`0x4339 cs_mbattle_chapter`、`0x4340 cs_mbattle_back2city`，应答 `0x4332/0x4336/0x4338/0x433a` 且 `back2city` 实际期望 `0x4332`，客户端另注册推送 `0x433d/0x433e/0x433f`；入口 `PM_FunctionManager::init` 硬编码 type `0x333`(819) 的 `PM_MMOCampaignInterface` → `PM_LayerMMoBigMap`（`gui_main_mmo.ccbi`）；`protocol.yaml` 漏记 `cs_mbattle_move` 的完整移动快照请求、误记 `back2city` 请求 int 且漏 `0x4332` 应答、对 info/chapter/do 只记录单字段；客户端读 `xml/rpgmap` 六表（101 章/2053 事件/22 对话/170 图标/437 训练师/5 盾章），schema v86 无 MMO 状态且服务端无 rpgmap 解析与初始章节/事件刷新/移动校验证据，5 条保留 generated stub 并登记 §6；无代码/schema 改动，基线 577/543/401-855 不变，见 `M18_GROWTH.md` §4.64），叠加此前切片 52 已完成组队系统（内部类 `TK_GroupData`，`protocol.yaml:10249-10358` 共 12 条 owner 请求，其中切片 16 已落地 `0x502A cs_generalteam_info`、`0x52D3 cs_doublematch_lineup`、`0x52D8 cs_doublematch_update_lineup` 三条 solo 入口，余 9 条取证冻结：`0x5015 create`、`0x5017 invite`、`0x501A invite_response`、`0x501F leaveteam`、`0x5021 disbandteam`、`0x5023 kick`、`0x5025 change_authority`、`0x5027 talk`、`0x502C change_teamtype`，应答均为对应 +1 的 `0x5016/0x5018/0x501B/0x5020/0x5022/0x5024/0x5026/0x5028/0x502D`，另有独立推送 `0x5019 sc_generalteam_invite_request`、`0x501D sc_update_generalteam_info`、`0x5029 sc_update_generalteam_talk`；入口为 `PM_FunctionManager::init` 硬编码 type `0x74` 的 `PM_GroupInterface`（资源 `gui_team_entrance.ccbi` → `gui_main_team.ccbi`），双排 type 715/规则 718、极限挑战 type 838/规则 838 均要求 2 人组队，`PM_LayerGroupMain::OnDoubleClick/OnExtremeClick` 以队长且成员数==2 为硬门槛；9 条请求/推送线序与错误码已从反编译逐条记录（create/invite 依赖目标玩家与 `0x5019` 邀请推送，invite_response 应答含 `TK_GroupMember`，kick/authority/leave 依赖共享成员/权限表并重置/广播，talk 需广播 `0x5029`，change_teamtype 只在 2 人队切换 1↔2/3）；schema v86 无组队表或角色列，单服单账号无法形成双成员/邀请/权限/聊天闭环，9 条保留 generated stub 并登记 §6；无代码/schema 改动，基线 577/543/401-855 不变，见 `M18_GROWTH.md` §4.63），叠加此前切片 51 已完成阿努比斯之门（`xml/functions:23` type 726「阿努比斯之门」，入口挂公会主面板 `PM_NodeAblusEntry`，内部类 `PM_AlubsManager` / `familycross` 前缀）28 条请求取证冻结（`0x3e1d info`、`0x3e1f sign`、`0x3e23 display`、`0x3e25 displayinfo`、`0x3e28 player_fly`、`0x3e3b war_info`、`0x3e3d self_info`、`0x3e3f drive_car`、`0x3e41 move`、`0x3e43 attack`、`0x3e45 city_dtl`、`0x3e47 site_dtl`、`0x3e49 fly_dtl`、`0x3e4f be_driver`、`0x3e52 drive_car_stop`、`0x3e54 mov_stop`、`0x3e56 mov_back`、`0x3e58 reborn`、`0x3e5b replay`、`0x3e5e own_site`、`0x3e60 season_rank`、`0x3e63 seasoninfo`、`0x3e65 familyrank`、`0x3e6c battle_get_rank`、`0x3e6f be_driver2`、`0x3e71 self_car`、`0x3e73 use_plane_skill`、`0x3e79 use_plane_laser`，应答为对应 +1 的 `0x3e1e..0x3e74`，`0x3e79` 期望 `0x3e7a` 但 manager 未注册；另有独立推送 `0x3e4b map_update`、`0x3e4c city_update`、`0x3e4d site_update`、`0x3e5d attack_update`、`0x3e69` 三族 Head_des 更新、`0x3e75 transport_effect`、`0x3e76 bomb_invalid`、`0x3e77 bomb_new`、`0x3e78` 光柱效果及 `0x3e6e` 战场结算；规则 `function_rule:80` 为每 2 天 1 轮、5 阶段、首日 0:00~24:00 报名、次日 20:30~21:00 开战、三方公会 7 传送门驯化资源精灵、10000 资源或 30 分钟资源多者胜、月度赛季、击杀/贡献与公会全服排名；配表仅 `reward` 726 三 mark×14 档（20425/90/55/20044/20007/20006/21071）、`email_system` 1130..1136 文案、`ablusboat` 1 条滑翔机（speed60/maxmember4/升级 20007×5000000+20008×1000）、`alubsiland` 7 mine×4 land 纯美术且 born0..2/sborn0..2 缺失、`airplane_skill` 60 条共用技能仅 id/name/icon/cd/skillcx，缺母舰解锁/编队/地图坐标/资源数值/赛季匹配与发奖附件；schema v86 无相关表，28 条保留 generated stub 并登记 §6；无代码/schema 改动，基线 577/543/401-855 不变，见 `M18_GROWTH.md` §4.62）；切片 50 已完成联盟大赛（`xml/function_rule:310` functionType 857 排位赛 / :324 functionType 858 联盟争霸战，入口为大地图动态事件 ID 0x358(856) 的 `PM_LeagueContestManager::tryShowFunction`，内部类 `PM_LeagueContestManager`）13 条请求取证冻结（`0x5e89 info/0x5e8b hall/0x5e8e score/0x5e90 score_fight/0x5e92 score_refresh/0x5e94 score_clear/0x5e96 score_rank/0x5e98 score_reward/0x5e9a final/0x5e9d fight_record/0x5e9f season_rank/0x5ea3 exchange_info/0x5ea5 exchange`，应答 `0x5e8a/0x5e8d/0x5e8f/0x5e91/0x5e93/0x5e95/0x5e97/0x5e99/0x5e9b/0x5e9e/0x5ea2/0x5ea4/0x5ea6`；`info` 回 u8 压缩 stage(>0x8c 按 (int8)raw+0x75 拆 stage/sub)+u32 stageEnd+u32+u32+u8 prepPhase+u8 scorePhase 并置 stage 变化标志，`hall/final/score/score_rank/season_rank` 行体为 `PM_LeagueContestPlayer`(u16 rank,String name,u32 serverID,u32 +0x2c,u8 sex,u16 level,u32 roleUID,u128 fightPower,u32,u32)，`score` 带 score/cdEnd/u16×3 与 4 对手，`score_fight` 内嵌 sc_fight_request，`score_reward` 行带 PM_RewardInfo，`season_rank` 两层分组循环，`exchange_info` 行带 cost/reward 两个 PM_RewardInfo，`exchange` 尾段带 PM_RewardInfo 且由冠军排位赛 UI 消费，`fight_record` 由决赛层独立解析 status+sc_fight_request+两段 String；协议 owner 同时承载冠军排位赛赛季兑换（+0x95/+0x98），config `initConfig` 直接 return 1；配表仅规则文本 `function_rule` 857/858、`halls` 8 条道馆展示、`email_system` 1210..1215/1240 文案、`item` 20430 联盟金币/20006 徽章/9231/9235..9241 头像框，`reward` 无 857/858 档，缺两周赛程/stage 表、1000 分/匹配/连胜/CD 清费、排名与参与/赛季奖、前 8 晋级与争霸战 3 阶段自动战斗/换位、8 道馆占位与每日收益倍率、徽章激活、兑换清单与回放存储；schema v86 无相关表，13 条保留 generated stub 并登记 §6；无代码/schema 改动，基线 577/543/401-855 不变，见 `M18_GROWTH.md` §4.61），叠加此前切片 49 已完成至尊杯（异星战场决赛，`xml/function_rule:11` functionType 702 / `function_rule:16` 与 `xml/functions:81` type 207「异星战场」，内部类 `PM_LastAlienWarDataManager`，由 `PM_WorldKingInterface+0x70` 持有）7 条请求取证冻结（`0x354f records` / `0x3552 list` / `0x3554 guess` / `0x3556 fight_replay` / `0x3558 info` / `0x355a stake_list` / `0x355c self_info`，应答为对应 +1 的 `0x3550/0x3553/0x3555/0x3557/0x3559/0x355b/0x355d`；`sc_alien_finals_info` 回 `u8 status,u8 round,u32 endTime` 并预取 self_info 与各轮小组列表，`sc_alien_finals_records` 为 `u8 type,u8 group,u16 count+count×p_alien_finals_round_record`（轮次=u8 round,u16 count+record 行：两段 String+u32 与 u8 isAtkWin,u64 replayUID），`sc_alien_finals_list` 复用 `PM_RaceFighter`（u32 roleID,String name,u128 fightPower,u16 level,u8 isMale,u8 title,u32 head,u8 vip），`sc_alien_finals_guess` 仅 1 字节 status 且 0 时续发 self_info，`sc_alien_finals_fight_replay` 直接回 `sc_fight_request` 回放帧，`sc_alien_finals_stake_list` 为 u16 cap3 + count×u32 押注额，`sc_alien_finals_self_info` 为 u32 roleID + u8 rank(<4) + u8 group(<9)；依赖跨战区至尊杯 8 组小组赛/淘汰赛/竞猜/战报回放与 207 每周三榜资格，配表仅 `worldekill` 20 档称号、`reward` 702 四档排名（1/2/3-4/5-8 的 21008/20007/32142）、`email_system` 1080..1088 文案与 207 三榜，缺赛程/分组/对阵/押注档与赔率/奖励附件表；schema v86 无 finals 状态，7 条保留 generated stub 并登记 §6；无代码/schema 改动，基线 577/543/401-855 不变，见 `M18_GROWTH.md` §4.60），叠加此前切片 48 已完成跨服竞技场（`xml/courtmoudle:12` type 817「跨服竞技场」/ `function_rule` 817，80 级，内部类 `PM_WorldPVP8RanksInterface` / `PM_WorldPVP8RanksManager`）11 条请求取证冻结（`0x4165 info` / `0x4167 rank` / `0x4169 buy` / `0x416c refresh_enemy` / `0x416e select_ger_type` / `0x4170 fight` / `0x4172 replay_list` / `0x4174 replay_detail` / `0x4177 ger_view_other` / `0x4179 self_rank` / `0x417b top_replay_list→0x417c`；`world_eight_pvpranks_reward` 8 rewardicon+85 accumulate+200 rewardpool+85 reward，`xml/item/item` 20085..20100 为 Type 19 飞机钥匙 `effect=""`，依赖 8 领域跨服排行榜/奖金池/月末跨区结算/战报回放/限时与永久飞机钥匙，客户端入口带 2017+season1 硬编码，schema v86 无 pvp8 状态，11 条保留 generated stub 并登记 §6；无代码/schema 改动，基线 577/543/401-855 不变，见 `M18_GROWTH.md` §4.59），叠加此前切片 47 已完成领域大师赛（道馆竞技 `xml/courtmoudle:11` type 815「道馆竞技」/ `function_rule` 815「领域大师赛」，80 级，内部类 `PM_PVP8RanksInterface` / `PM_PVP8RanksManager`）10 条请求取证冻结（`0x413d info` / `0x413f rank` / `0x4141 buy` / `0x4144 save_pos` / `0x4146 select_ger_type` / `0x4148 fight` / `0x414a replay_list` / `0x414c replay_detail` / `0x414f view_other` / `0x4151 self_rank`；9 条有 UI 入口而 `0x4144 save_pos` 零调用且请求 2×u32/应答读 3×u32 不一致；与 type 813 道馆 `PM_DojangManager`、type 817 跨服竞技场 `PM_WorldPVP8RanksManager`、切片 17 `PM_MapHallsManager` 均不同；依赖 8 领域跨玩家排行榜、共享次数与购买价格、22:00 邮件结算、战报回放及客户端硬编码挑战资格，`dojang_rank_reward` 8 图标+148 档奖励缺物品绑定，8 个领域徽章物品 32058..32065/32068..32075 无 `effect`，schema v86 无 pvp8 状态，10 条保留 generated stub 并登记 §6；无代码/schema 改动，基线 577/543/401-855 不变，见 `M18_GROWTH.md` §4.58），叠加此前切片 46 已完成 3V3 积分赛余量（`xml/functions:80` / `xml/courtmoudle:6` type 206「3v3」45 级，内部类 `PM_3v3MatchInterface` / `PM_3v3ReportUnit`）7 条请求取证冻结（`0x34c1 cs_team_refresh` / `0x34c3 cs_team_fight` / `0x34cc cs_team_self_record` / `0x34cf cs_team_move` / `0x34db cs_team_new_status` / `0x34d3 cs_team_fight_replay` / `0x34d5 cs_team_self_fight_replay`，连同切片 18 的 3 条展示查询合并；入口 45 级可达但缺跨玩家赛季/3 人 KOF 匹配/战报回放存储与刷新/购买/积分公式，`reward` type 206 的 16 档排名奖励及 `union_technology` 108000..108100 Addbuff Type 8 阶梯已补记但仍无发奖/公式映射，7 条保留 generated stub 并移入 §6；无代码/schema 改动，基线 577/543/401-855 不变，见 `M18_GROWTH.md` §4.57），叠加此前切片 45 已完成华丽大赛旧实现 `PM_PerfectRaceInterface`（`xml/functions`
  type 208「华丽大赛」旧并行实现，协议前缀 `cs_race_*`，12 条已登记 + 2 条
  `cmd:null`）取证冻结（当前 `PM_FunctionManager::init` 对 type 0xd0 只实例化
  `PM_LayerKingRaceInterface`，旧类零构造调用点、入口/刷新/规则回调都只查
  `PM_LayerKingRaceInterface` 并注册 `0x3482`，旧 UI 层均不可达；旧协议线序、
  共用 `xml/race`/规则 208/`reward` 208 与状态缺口已记录，12 条保留 generated
  stub 并移入 §6；无代码/schema 改动，基线 577/543/401-855 不变，见
  `M18_GROWTH.md` §4.56），叠加此前切片 44 已完成异星战场（`xml/functions` type 207「异星战场」，
  规则 207，内部类 `PM_WorldKingInterface` / `PM_WorldKing*` /
  `PM_LayerWorldKing*`）19 条请求取证冻结（`0x3521 info/0x3524
  first_five/0x3527 kill_num_rank/0x352a kill_continuous_rank/0x352d
  guess_info/0x352f guess/0x3531 reset/0x3533 fight/0x3535 sign/0x3537
  self_record/0x3539 record/0x353e self_fight_replay/0x3540 fight_replay/
  0x3543 leave/0x3545 view_other/0x3547 view_other_dtl/0x3548 buy_times/
  0x354a active/0x355f self_rank`，另有未登记推送 `0x3523/0x353d/0x3542/
  0x3544`；7 个 `cs_alien_finals_*` 包装方法转发 `PM_LastAlienWarDataManager`，
  其真实请求 `0x354f..0x355c` 已在切片 49 冻结；入口 50 级 + VIP6，配表仅
  `worldekill` 20 档称号与 `reward` type 207 三榜 48 条；依赖多玩家战榜/
  挑战换位/血量继承/15 秒保护/三榜/连胜竞猜/每周赛季与跨战区至尊杯，schema
  v86 无状态，19 条保留 generated stub 并移入 §6；无代码/schema 改动，基线
  577/543/401-855 不变，见 `M18_GROWTH.md` §4.55），叠加此前切片 43 已完成跨服公会战（`xml/functions` type 405，规则文本称
  「最强公会赛」，内部类 `TK_UnionWarDataManager` / `TK_LayerUnionWar` /
  `TK_LayerUnionWarMain`）与公会副本（`xml/functions` type 408，内部类
  `TK_UnionChapterData` / `TK_UnionChapterConfig` /
  `TK_LayerUnionChapterMain`）17 条请求取证冻结（公会副本 7 条：
  `0x35a0 open_state/0x35a3 boss_info/0x35a6 attack_boss/0x35a8
  select_instance/0x35aa reward_info/0x35ac get_reward/0x35af
  buy_attack_time`，应答为对应 +1 的 `0x35a1/0x35a4/0x35a7/0x35a9/0x35ab/
  0x35ad/0x35b0`；跨服公会战 10 条：`0x3585 info/0x3587 sign/0x358c
  fighter_info/0x358e attack/0x3590 result/0x3593 get_fight_record_list/
  0x3597 replay/0x3599 get_fighter_history/0x35b2 get_fighter/0x35b4
  select_fighter`，另有未登记推送 `0x359a` 历史战绩、`0x359b` 战况星级、
  `0x359c` 报名状态；入口为公会主面板子节点，公会副本客户端要求公会≥2 级而
  服务端公会等级恒 1，跨服公会战要求 ≥20 人公会与跨服匹配；配表仅
  `union_dungeon` 40 副本×8 boss（占位名、无血量/阵容/奖励）与
  `unionwar_report_richbox`，缺次数/价格/奖励/Boss 数值与公会战赛季/匹配/
  排行/战报表；schema v86 仅有基础 `guild`/`guild_member` 无任何副本或公会战
  状态，17 条保留 generated stub，移入 §6；无代码/schema 改动，基线
  577/543/401-855 不变，见 `M18_GROWTH.md` §4.54），叠加此前切片 42 已完成暗影竞技场（`xml/function_rule` 规则 10001；
  当前 `xml/functions`/`courtmoudle` 无入口，客户端内部类
  `PM_ShadowPvpManager` / `PM_ShadowPvpMain`）取证冻结（12 个已登记
  `cs_mirageRank_*` 请求命令 = 12 条 generated stub 记录；请求
  `0x4dcb info/0x4dcd topRank/0x4dd0 buyTimes/0x4dd2 refresh/0x4dd4 fight/
  0x4dd6 task/0x4dd9 drawTask/0x4ddb reddot/0x4ddd shop/0x4de0 buy/
  0x4de2 record/0x4de5 showRank`，应答为对应 +1 的
  `0x4dcc/0x4dce/0x4dd1/0x4dd3/0x4dd5/0x4dd7/0x4dda/0x4ddc/0x4dde/0x4de1/
  0x4de3/0x4de6`；客户端默认 `state=2` 关闭、`initConfig` 空实现、无外部
  create 调用点；配表仅 `mirage_expend` 4 行（属幻影转化）与 `item 30020`
  暗影水晶，规则 10001 仅文本（前 1000 名每日 20:00 结算、14 天赛季清空数据
  与水晶、排行榜 5000），缺排名/任务奖励、商店、次数与积分规则及跨玩家防守
  状态；schema v86 无任何相关状态，12 条保留 generated stub，移入 §6；无代码/
  schema 改动，基线 577/543/401-855 不变，见 `M18_GROWTH.md` §4.53），叠加此前切片 41 已完成无尽深渊（type 203，客户端内部类
  `TK_LayerHuaRong` / `TK_NodeHuaRong`）取证冻结（12 个已登记请求命令 =
  18 条 generated stub 记录，另有 `TK_NodeHuaRong::onSweepClick` 内联发出的
  `0x2c73` 未进 protocol.yaml/stub_report；请求
  `0x2c25 info/0x2c28 info_on/0x2c2f last_rank_list/0x2c31 cur_rank_list/
  0x2c39 buy/0x2c43 fight/0x2c57 rank/0x2c60 open_time/0x2c6a succ_reward/
  0x2c6d select/0x2c6f pass/0x2c71 reward_view`，应答
  `0x2c26/0x2c27/0x2c29/0x2c30/0x2c32/0x2c3a/0x2c44/0x2c58/0x2c61/0x2c6b/
  0x2c6e/0x2c70/0x2c72`，未登记失败应答 `0x2c2a`、扫荡 `0x2c73→0x2c74`
  与推送 `0x2c4d/0x2c76`；入口 `xml/functions` type 203 无尽深渊 20 级 /
  `courtmoudle` type 203 unlocklv 20；配表仅 `huarong_dungeon` 192 行
  （4 难度 ×3 路径 ×16 关，除 Name/addMorale/boss_postion/dungeon_icon 外
  Number/coin/exprole/expgeneral/dropitem1/2 全 0）、`huarong_pass_reward`
  31 个阈值（10..300，200 重复）、`huarong_star_reward` 4×前 10 名金币，
  规则 705 仅文本；缺关卡行到 300 关的映射、敌人阵容/等级/数值、闯关与
  扫荡奖励内容、鼓舞上限与次数恢复、自动战斗门槛、跨玩家当前/上期排行与
  每日/赛季结算、称号 needtype 6 进度；schema v86 无任何 hron 状态，12 条
  命令保留 generated stub（`0x2c73` 未注册），移入 §6；无代码/schema 改动，
  基线 577/543/401-855 不变，见 `M18_GROWTH.md` §4.52），叠加此前切片 40 已完成符文争夺战（StoneWar）剩余 8 条请求取证冻结
  （`PM_StoneWarData` / `PM_LayerStoneWarFight` / `TK_RoleData`：请求
  `0x2ab6 compose/0x2ab8 get_target/0x2abb fight/0x2abd use_protect/
  0x2abf buy_attacktime/0x2ac2 fight_ten/0x2ac7 multi_compose/0x2ac5
  plunder_protecttime`，应答 `0x2ab7/0x2ab9/0x2abc/0x2abe/0x2ac0/0x2ac3/
  0x2ac8/0x2ac6` 及推送 `0x2ac1`；入口 type 205「符文争夺战」60 级；依赖
  跨玩家碎片/掠夺战斗/免战与次数恢复，服务端 schema v86 无 StoneWar 状态，
  8 条保留 generated stub，移入 §6；无代码/schema 改动，基线 577/543/401-855
  不变，见 `M18_GROWTH.md` §4.51），叠加此前切片 39 已完成 `PM_WorldRankMatchManager` 冠军排位赛 18 条
  请求取证冻结（17 个命令号，解析入口 type 832 `PM_WorldRankMatchInterface`
  120 级 VIP1，`onEntryClicked`/`TK_SceneLoading` 发 `0x4651/0x465a/0x4665`；
  仅加载 `worldrankmatch_reward` 30 行排名奖励表，缺赛季/匹配/三队布阵/
  装备独立槽/积分升降级/每日结算/购买刷新价格与跨服排行状态，服务端 mode 2
  明确未建模；18 条保留 generated stub，移入 §6；无代码/schema 改动，基线
  577/543/401-855 不变，见 `M18_GROWTH.md` §4.50），叠加此前切片 38
  已完成 `PM_ZoomMapManager` 世界地图/异兽入侵 9 条
  请求 + 3 推送取证冻结（请求 `0x5e25 time/0x5e27 info/0x5e2a boss_info/
  0x5e2d refresh_info/0x5e30 fight/0x5e32 evilEye/0x5e34 rank/
  0x5e37 rankReward/0x27a3 role_big_map_key`，应答 `0x5e26/0x5e29/0x5e2c/
  0x5e2f/0x5e31/0x5e33/0x5e36/0x5e39/0x27a4`，其中 info/boss_info/
  refresh_info/rank/rankReward 5 组 +2 非连续应答未登记；另推 `0x5e3a/
  0x5e3b/0x5e3c`；入口为 `PM_LayerHome::onResetWnd:1311` 无条件创建
  `PM_NodeBigZoomMapEntrance` 及 `taskFunctionJump(0x356)`；配表仅
  `guandu_map` 38 路点/104 条边与 `evilorg_bossType` 7 行立绘，缺活动时钟/
  Boss 刷点与数值/战斗与奖励/雷达/全服排行与奖励/地图位置持久化；服务端 9 条
  全为 generated stub（`12970–13143` 注册 `18555–18563`）且 time 全 0、info
  空列表阻断异兽玩法，9 条保留 generated stub，移入 §6，无代码/schema 改动，
  基线 575/538/401-855 不变，见 `M18_GROWTH.md` §4.41），叠加此前切片 37
  已完成 `PM_ThemeBossManager` 主题BOSS/王者Boss 14 条
  请求取证冻结（请求 `0x4845 info/0x4849 donate/0x484b qte/0x484d reward/
  0x484f welcome/0x4851 process_reward_info/0x4853 world_rank/0x4855 log/
  0x4857 rank_reward_info/0x4859 show_history/0x4895 discount_ticket_info/
  0x4897 discount_ticket_active/0x4899 discount_ticket_cancel/
  0x489b discount_ticket_read`，应答全部 request+1，另有两推送
  `0x4848 sc_titleboss_world`、`0x485c sc_titleboss_first_role_info`；
  `xml/function_rule:413` type 873/0x369 仅帮助规则，入口按 commonconfig
  100 级或 VIP3 门控，`info` 的 endTime=0
  阻断主界面；配表仅 `themeboss_activity` 9 行展示资源、`themeboss_boss`
  1 行骨架路径、`themeboss_donate` 14 行分值、`themeboss_equip` 308 行白名单、
  `themeboss_qte` 7 行 QTE 分值、`voncher_description` 28 行代金券文案/价格，
  缺活动开放与进度/BOSS 血量/QTE 次数/阶段与排行奖励/历史与首杀/全服排行/
  代金券钱包与核销；服务端 13 条为 generated stub（`11642–11872` 注册
  `18450–18463`），`discount_ticket_info` 沿用 M44 空列表实现，13 条保留
  generated stub，移入 §6，无代码/schema 改动，基线 575/538/401-855 不变，
  见 `M18_GROWTH.md` §4.40），叠加此前切片 36 已完成 `PM_PuzzleManager` 宝可梦消消乐 11 条请求
  取证冻结（请求 `0x59d9 info/0x59df fight_dungeon/0x59e1 enter_dungeon/
  0x59e3 buy_count/0x59e5 buy_step/0x59e7 cube_move/0x59e9 cube_fight/
  0x59eb check/0x59ed rank/0x59f0 stop_game/0x59f4 cube_reward`，应答
  `0x59de/0x59e0/0x59e2/0x59e4/0x59e6/0x59e8/0x59ea/0x59ec/0x59ef/0x59f1/
  0x59f5`，其中 info+5 与 rank+2 两组非连续应答未登记；入口 type 844/0x34c
  65 级可达；配表仅 `xml/elimination/chapter` 20 行关卡名/等级/图片与
  `block` 14 行方块展示/音效，缺盘面生成/权重/积分与奖励数值/守卫阵容/次数与
  能量价格/排行奖励，服务端 11 条全为 generated stub（`9914–10054` 注册
  `18331–18341`）且 info state=0 阻断进图，11 条保留 generated stub，移入 §6，
  无代码/schema 改动，基线 575/538/401-855 不变，见 `M18_GROWTH.md` §4.39），
  叠加此前切片 35 已完成 `PM_PracticelandManager` 修行之地 8 条请求 + 推送
  `0x56bc sc_role_update_practice_score` 取证冻结（请求 `0x56b9 info/0x56bd buy/
  0x56bf challenge_level/0x56c2 mapinfo/0x56c4 step_buy/0x56c6 move/0x56c8 fight/
  0x56ca exit`，应答 `0x56ba/0x56be/0x56c0/0x56c3/0x56c5/0x56c7/0x56c9/0x56cb`
  全为 request+1；入口 type 829/0x33d 55 级可达；配表仅 `practiceland` 15 行
  关卡名/战力、`practiceland_event` 9 行事件名/图标、`allbuy` id5/6 价格与
  `shop 61000` 9 行积分商品，缺棋盘布局/事件效果/积分与奖励/怪物阵容/次数与
  步数状态，服务端 8 条全为 generated stub（`9724–9831` 注册 `18318–18325`）且
  `challenge_level` 回 0 阻断进图，8 条保留 generated stub，移入 §6，无代码/
  schema 改动，基线 575/538/401-855 不变，见 `M18_GROWTH.md` §4.38），叠加此前
  切片 34 已完成 `PM_GoldenMinerManager` 技巧大师赛（黄金矿工）14 条 + 3 推送 + 充值回调
  `0x29ed` 取证冻结（请求 `0x4b65 time/0x4b67 info/0x4b69 exchange/0x4b6b startmatch/
  0x4b6f cancelmatch/0x4b72 gameinfo/0x4b75 catch/0x4b78 task/0x4b7b commit_task/
  0x4b7d rank/0x4b80 reward/0x4b83 gaming/0x4b86 pay_reward/0x4b88 quit`，应答
  `0x4b66/0x4b68/0x4b6a/0x4b6c/0x4b70/0x4b73/0x4b76/0x4b7a/0x4b7c/0x4b7f/
  0x4b82/0x4b85/0x4b87` 与同号空 quit，另推送 `0x4b6d matchsuccess/0x4b74
  gamescore/0x4b77 gameend`，4 组 +2 非连续应答与 quit 同号映射未登记；入口依赖
  `0x62ee` 小游戏列表 gameType=4（当前 stub 空列表）且 `time` 全 0 使 `isShowTime`
  为假；配表仅 `technic_match` 1 行单局参数、`technic_match_game` 4 行静态 ccbi、
  `technic_match_recharge` 7 行充值档位，缺活动时钟/匹配对手/每日次数与兑换/成就
  任务/局后与排行奖励/充值到账/邮件发奖，服务端 14 条全为 generated stub
  （`5870–6022` 注册 `18028–18041`），14 条保留 generated stub，移入 §6，无代码/
  schema 改动，基线 575/538/401-855 不变，见 `M18_GROWTH.md` §4.37），叠加此前
  切片 33 已完成 `PM_GodSpBreakUpManager` 神兽突破/放生 7 条取证冻结
  （请求 `0x48b7 breakInfo/0x48b9 break/0x48bb breakRankTop/0x48bd breakRank/
  0x48bf breakRank_rewardPreview/0x48c2 breakRank_reward/0x48c4
  breakRank_dailyRewardPreview`，应答 `0x48b8/0x48ba/0x48bc/0x48be/0x48c1/
  0x48c3/0x48c6`，无推送；仅 `rewardPreview +2` 与 `dailyRewardPreview +2`
  两组非连续应答未登记；入口为主城 CCB `onBreakUpRankListClick` 发
  `breakRankTop(0)` 打开 `PM_LayerBreakUpRank`，以及精灵装备按钮
  `onBreakUpClick` 发 `breakInfo(gerUID)` 打开 `PM_LayerGodSpBreakUp`；配表仅
  `alphager_breakMenuConfig` 10 行页签图、`alphager_breakskill` 1 行技能描述、
  邮件 1225/1226 排行奖励文案，缺突破等级/额外属性/消耗道具与数量/技能解锁/
  主分榜奖励档位/每日奖励区间/发奖状态；服务端 7 条全为 generated stub
  （`5772–5869` 注册 `18021–18027`）且 `ger` 无 breakLevel/突破属性列，
  排行领奖依赖跨玩家全服数据，单玩家无法闭环，7 条保留 generated stub，
  移入 §6，无代码/schema 改动，基线 575/538/401-855 不变，见
  `M18_GROWTH.md` §4.36），叠加此前切片 32 已完成 `PM_FriendshipCompetitionManager` 友谊比拼 21 条
  取证冻结（请求 `0x58ad/0x58b1/0x58b5/0x58b8/0x58ba/0x58bc/0x58be/0x58c1/
  0x58c4/0x58c7/0x58ca/0x58cc/0x58ce/0x58d1/0x58d3/0x58d5/0x58d7/0x58d9/
  0x58db/0x58dd/0x58df`，应答 `0x58b0/0x58b2/0x58b7/0x58b9/0x58bb/0x58bd/
  0x58bf/0x58c2/0x58c6/0x58c9/0x58cb/0x58cd/0x58d0/0x58d2/0x58d4/0x58d6/
  0x58d8/0x58da/0x58dc/0x58de/0x58e0`，另推送 `0x58b4 msg`、`0x58c0 notice`
  与客户端 `0x58c3`，其中 `info+3/all_team+2/reward+2/bountyTask_info+2/
  boss_info+2` 五组非连续应答未登记；入口 `xml/activity` 第 19 行
  `activity_id=18`「友谊比拼」经 `PM_NodeActivityEntryAll`/`PM_LayerHome` 创建
  `PM_NodeFriendshipCompetitionEntrance`，启动/入口发 `0x58ad`，可见性由
  `info` 的 `startTime/endTime` + `serverTime` 判定；配表仅
  `friendship_competition` 7 行任务文案/次数/友谊值、`secretplace_boss` 10 行
  Boss 展示字段、规则 840/865 中文说明（10 人团/6h CD、每日多系统任务、
  个人/团队两列里程碑、全队共享时空秘境 Boss/阵眼/次数赠送/赛季重置）与
  邮件 1193/1194/1195/1219/1220 文案，缺活动时钟、任务奖励、Boss 数值与
  奖励档位、邮件附件与发奖状态；服务端 21 条全为 generated stub（`info`
  31 标量 0、多组空应答/缺 `PM_RewardInfo`/战斗结构错位）且相邻
  `PM_FriendshipCampManager` 17 条、`Proto_campDefense` 9 条也全是 stub，
  Role/Catalog/repository 无团队/Boss/赛季状态，21 条保留 generated stub，
  移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线
  575/538/401-855 不变，见 `M18_GROWTH.md` §4.35），叠加此前 M54 A3 切片 31 已完成 `PM_FishingMatchManager` 钓鱼大赛 5 条取证冻结
  （`0x5655 cs_fishingCompetition_info→0x5656`、
  `0x5657 cs_fishingCompetition_rod_open→0x5658`、
  `0x5659 cs_fishingCompetition_rod_close→0x565a`、
  `0x565b cs_fishingCompetition_rank→0x565d`、
  `0x565f cs_fishingCompetition_reward→0x5661`，另推送 `0x565e finishTarget`；
  入口 `xml/functions`/`courtmoudle` type 828（90 级）及启动自动 `0x5655`、
  Court/Proving/FunctionManager 的 `0x33c` 分支均可达；配表仅
  `xml/fishingmatch` 8 条 preview 鱼类与 11 档排名展示区间（无奖励内容）、
  `xml/fishing` 静态鱼竿/鱼篓/渔场与 `xml/item/item` 33060..33067 Type 92
  特殊鱼，规则 828 仅写明周末 10:00-12:00/目标鱼种数量/按完成用时排行/
  邮件发奖，缺场次与目标排期、咬钩概率/权重、每档排名奖励道具与数量、
  邮件发奖状态；服务端 5 条 stub 中 `info/rank/reward` 全 0，`rod_open`/
  `rod_close` 回 status=0 伪成功，普通钓鱼 `PM_FishManager` 9 条也全为
  generated stub，Role/Catalog/repository 无钓鱼与比赛状态，2 组非连续应答
  及 `0x565e` 推送未登记，5 条保留 generated stub，移入
  `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线 575/538/401-855
  不变，见 `M18_GROWTH.md` §4.34），叠加此前 M54 A3 切片 30 已完成 `PM_EatKingManager` 干饭王 10 条取证冻结
  （`0x4b01 cs_foodie_time→0x4b02`、`0x4b03 cs_foodie_info→0x4b04`、
  `0x4b05 cs_foodie_start→0x4b06`、`0x4b07 cs_foodie_eat→0x4b08`、
  `0x4b09 cs_foodie_end→0x4b0a`、`0x4b0b cs_foodie_task→0x4b0d`、
  `0x4b0e cs_foodie_commit_task→0x4b0f`、`0x4b10 cs_foodie_buy_count→0x4b11`、
  `0x4b12 cs_foodie_rank→0x4b14`、`0x4b15 cs_foodie_reward→0x4b17`，无推送；
  入口为主界面小游戏 `0x62ee` gameType=3 → `PM_EatKingEntrance`（等级 ≥120 且
  活动窗口内）→ 发 `task/info` 打开 `PM_LayerEatKingMain`；配表仅
  `foodie_resource` 3 主题资源 / `foodie_task` 6 条任务与次数 / `foodie_language`
  74 条气泡文案，规则 886 只列 VIP1/2/5/10/15 免费次数与 5 分钟/500 分上限/
  60000 排行门槛，缺活动时钟、完整 VIP 与购买价格、食物正负分/加倍/中毒概率、
  任务进度来源与全服排行奖励/邮件发奖状态；服务端 10 条 stub 只回全 0 或空表，
  3 组非连续应答未登记且 Role/Catalog/repository 无状态，10 条保留 generated stub，
  移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线 575/538/401-855
  不变，见 `M18_GROWTH.md` §4.33），叠加此前 M54 A3 切片 29 已完成 `PM_CrossFogManager` 迷雾探索 14 条取证冻结
  （`0x62d4/0x62d6/0x62d8/0x62da/0x62dd/0x62e0/0x62e3/0x62e6/0x62e8/0x62ea/
  0x62ec/0x62ee/0x62f2/0x62f5`，应答 `0x62d5/0x62d7/0x62d9/0x62db/0x62de/
  0x62e1/0x62e4/0x62e7/0x62e9/0x62eb/0x62ed/0x62ef/0x62f3/0x62f6` 及推送
  `0x62f1/0x62df`；入口为主界面小游戏 `0x62ee` 列表 gameType=1 →
  `PM_CrossFogEntrance`，规则要求等级 >80 或 VIP >3，关闭菜单
  `goFunction(0x12d=301)` 仅回主页；配表仅 `xml/crossfog` 4 张静态表
  （`fog_exploration` 50 关速度、`fog_exploration_main` 5 场景/无敌 8 秒/
  积分 1..6、`fog_achievement_reward` 32 档、`fog_rank_reward` 7 档），
  缺活动时钟/票数钻石价/障碍落物/积分随机/成就排行状态，客户端本地实时飞行
  生成落物且 `initConfig` 只读 4 表；服务端 14 条 stub 多不写应答或只回全 0
  占位，`0x62ee` 空列表、`is_open` 无 stage、`info` 全 0，且 Role/Catalog/
  repository 无 crossfog 状态，14 条保留 generated stub，移入
  `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线 575/538/401-855
  不变，见 `M18_GROWTH.md` §4.32），叠加此前 M54 A3 切片 28 已完成 `PM_FarmerBattleManager` 农场大作战 14 条取证冻结
  （`0x4a39/0x4a3b/0x4a3d/0x4a3f/0x4a41/0x4a43/0x4a45/0x4a47/0x4a49/0x4a4c/
  0x4a4f/0x4a51/0x4a55/0x4a57`，应答 `0x4a3a/0x4a3c/0x4a3e/0x4a40/0x4a42/
  0x4a44/0x4a46/0x4a48/0x4a4b/0x4a4e/0x4a50/0x4a52/0x4a56/0x4a59` 及推送
  `0x4a54/0x4a5a`；入口为大冒险邀请与主界面小游戏 `0x62ee`，配表仅
  `farmbattle_resource` 7 行 / `farmbattle_charge` 3 行 / `farmbattle_buff`
  87 行（7 主题 UI 与充值 buff），规则 885/邮件 1235–1280 缺体力/三区产出/
  贡献榜/战报/8 组领奖/活动时钟数值，服务端 `0x62ee` 空列表、`0x29ec` 无
  `0x29ed`、`0x4a3a` 全 0 窗口且三组非连续应答/两 push 未登记，双阵营共享
  状态与 Role 状态全无，14 条保留 generated stub，移入 `M54_CLOSURE_SCOPE.md`
  §6，无代码/schema 改动，基线 575/538/401-855 不变，见 `M18_GROWTH.md`
  §4.31），叠加此前切片 27 已完成 `PM_TwinsManager` 双子副本 14 条取证冻结
  （`0x3c29/0x3c2b/0x3c2d/0x3c38/0x3c3a/0x3c3c/0x3c3e/0x3c40/0x3c45/0x3c49/
  0x3c4e/0x3c4f/0x3c51/0x3c56`，应答 `0x3c2a/0x3c2c/0x3c2e/0x3c39/0x3c3b/
  0x3c3d/0x3c3f/0x3c41/0x3c46/0x3c4a/0x3c53/0x3c50/0x3c52/0x3c57` 及推送
  `0x3c2f/0x3c44/0x3c54`；入口 type 709「双子」60 级 / `taskFunctionJump(0x2c5)`，
  规则为 10 人跨服 2 阶段 4+2 首领/专精 100%-50%/血量免疫换位/40 分钟/
  5 档伤害排名宝箱，但 `initAirCraftTemplete`/`initDragonIslandTempLete`/
  `initDragonBoxTemplete` 均为 `return 1` 空实现、无 `xml/twins*` 配表、
  战场/矿点/玩家/伤害榜/奖励全部由服务端下发，Role 无任何双子状态，14 条
  保留 generated stub，移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，
  基线 575/538/401-855 不变，见 `M18_GROWTH.md` §4.30）。切片 26 已完成 `Proto_maze` 究极之洞（迷宫）10 条取证冻结
  （`0x61a9/0x61ab/0x61ad/0x61b1/0x61b3/0x61b9/0x61bb/0x61bd/0x61c1/0x61c4`
  对应应答 `0x61aa/0x61ac/0x61ae/0x61b2/0x61b4/0x61ba/0x61bc/0x61be/0x61c2/
  0x61c5` 及 push `0x61b5/0x61b6/0x61b7/0x61b8/0x61bf/0x61c0/0x61c3`；入口为
  `guandu_map` keyPoint `100000 究极之洞 buildingType=870` 与
  `taskFunctionJump(0x366)`，type 819 实际归 `PM_MMOCampaignInterface`；
  `xml/maze` 6 表仅 210 张 15×25 静态地形/摆件模板与文案资源，缺层数/mapID
  生成、怪物/Boss/宝箱/商店/对话/生存计步与周榜奖励数值，Role 无迷宫状态，
  10 条保留 generated stub，移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema
  改动，基线 575/538/401-855 不变，见 `M18_GROWTH.md` §4.29）。切片 25 已完成 `Proto_campDefense` 保卫营地 9 条取证冻结
  （`0x6271/0x6278/0x627a/0x627c/0x6280/0x6282/0x6285/0x6287/0x628a`，应答
  `0x6277/0x6279/0x627b/0x627d/0x6281/0x6283/0x6286/0x6289/0x628b` 及 push
  `0x627e/0x627f`；入口挂在未实现的友谊竞赛面板，依赖 `0x58b0` 活动窗口/
  营地/营地币；缺 Boss 属性/阶段时钟/技能触发数值/奖励与营地币经济，9 条
  状态全由服务器驱动且需营地成员共享 Boss，9 条保留 generated stub，移入
  `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线 575/538/401-855 不变，
  见 `M18_GROWTH.md` §4.28）。切片 24 已完成 `PM_CampaignManager` 冒险/战役 14 条取证冻结
  （`0x3fad/0x3faf/0x3fb1/0x3fb3/0x3fb6/0x3fb8/0x3fba/0x3fbc/0x3fbe/0x3fc1/
  0x3fc4/0x3fc6/0x400e/0x400f`，另推 `0x3fb5`；入口 type 303 1 级可达，但
  普通战斗/扫荡/快速/章节领奖/查看章节/背包满 8 条无客户端调用点且战斗 UI
  空实现，`campaign_chapter` 无 boss/coin/exp 行，缺失挂机速率/上限/tri 事件/
  quick 价格/elixir 公式/raid 规则/rank 赛季奖励且 Role 无战役状态，14 条保留
  generated stub，移入 `M54_CLOSURE_SCOPE.md` §6，无代码/schema 改动，基线
  575/538/401-855 不变，见 `M18_GROWTH.md` §4.27）。切片 23 已完成 `PM_AdvBossMananger` 挑战 Boss 7 条取证冻结
  （`0x3f49/0x3f4e/0x3f50/0x3f52/0x3f55/0x3f57/0x3f59`，另推 `0x3f54`；入口
  type 304/15 级可达，协议与 function_rule 304 规则可读，但无任何 Boss 轮换/
  血量/伤害片段/碎片奖励/VIP 购买配置表，客户端 `21000112` 本地化 JSON 缺失，
  Role 无挑战状态；7 条保留 generated stub，无代码/schema 改动，基线
  575/538/401-855 不变，见 `M18_GROWTH.md` §4.26）。切片 22 已完成 `PM_DimensionSpaceManager` 次元空间 10 条取证冻结
  （`0x5d5d/0x5d5f/0x5d61/0x5d63/0x5d65/0x5d68/0x5d6a/0x5d6d/0x5d6f/0x5d71`，
  入口 type 851 20 级但 `createEntryDialog` 返回 0；全部配表只有
  `xml/function_rule` 851 中文规则，无难度/怪物/强化/奖励池/刷新/扫荡/
  排行榜数据，Role 无次元空间状态与跨玩家排行；10 条保留 generated stub，
  无代码/schema 改动，基线 575/538/401-855 不变，见 `M18_GROWTH.md` §4.25）。
  切片 21 已完成赏金/史诗副本 `PM_BountyManager` 5 条真实实现
  （`0x3bc7 cs_bounty_self_info → 0x3bc8`、`0x3bca cs_bounty_changllenge →
  0x3bcb`、`0x3bcc cs_bounty_buy_times → 0x3bcd`、`0x3bce
  cs_bounty_buy_get_reward → 0x3bcf`、`0x3bd3 cs_bounty_get_unlock →
  0x3bd4`；入口 type 837 史诗副本 30 级，解析 `xml/bounty/bounty_dungeon`
  30 个 boss 与 `xml/bounty/bountyrreward` 30 组奖励，复用章节 boss 副本
  走标准战斗管线；schema v85 的 `role_bounty_state`/`role_bounty_tier`/
  `role_bounty_unit` 三表 + v84→v85 迁移，`vertical_slice` 3 步 +
  `persistence_check` phase 138 三条；基线升至 575/538/401-855，见
  `M18_GROWTH.md` §4.24）。切片 20 已完成王者争霸（华丽大赛）`PM_LayerKingRaceInterface`
  余量 7 条取证冻结（`0x3483/0x3487/0x3489/0x348d/0x348f/0x3491/0x3498`；
  `createEntryDialog` 恒返回 0 原 UI 不可达，`xml/race` 与 `function_rule` 208
  规则互相矛盾且无赛程/报名/分组/竞猜赔率/邮件奖励配表，服务端仅 M36 空赛季
  与演示淘汰赛，余 7 条保留 generated stub；无代码/schema 改动，基线
  572/535/396-860 不变，见 `M18_GROWTH.md` §4.23）。切片 19 已完成极限挑战 `PM_ExtremeFightManager` 7 条与无尽之塔
  `PM_EndlessTowerManager` 10 条取证冻结（极限挑战入口 type 838/95 级可达，有
  `xml/exchapter` 50 关与 `xml/exchapterreward` 两榜 19 档，但依赖双人组队/镜像
  与双榜排行，缺赛季周期、每日重置、初始/购买次数与价格、镜像刷新、助战奖励
  池及排行发奖规则；无尽之塔仅规则 849 且 `initConfig` 空实现、无任何配表，
  全服累计/个人排行/商店/增益/次数全依赖协议与服务器状态；17 条均保留
  generated stub，无代码/schema 改动，基线 572/535/396-860 不变，见
  `M18_GROWTH.md` §4.22）。切片 18 已完成 `PM_3v3MatchInterface` 三条展示查询取证冻结
  （`0x34bd cs_team_pk_info → 0x34c0 sc_team_pk_close` + push `0x34be
  sc_team_pk_open`、`0x34c6 → 0x34c7 cs_team_rank`、`0x34c9 → 0x34ca
  cs_team_record`）：跨玩家赛季/总排行/他人战报流，缺赛季时间、匹配队伍、
  积分金币经验公式、排名奖励与购买价格配置，且 `role_info` 字段 48..50 恒 0、
  `0x27b0/0x27b1/0x27b2` 与同 owner 写接口全部未实现，只能返回空表或编造数据，
  移入 §6 延期冻结（无代码/schema 改动，`vertical_slice` 572 /
  `persistence_check` 535 / `stub_report` 396/860 不变，见 `M18_GROWTH.md`
  §4.21）。切片 17 已完成 `PM_MapHallsManager` 道馆系统 9 条取证冻结
  （`0x5eec/0x5eed`、`0x5eee/0x5eef`、`0x5ef0/0x5ef1`、`0x5ef2/0x5ef3`、
  `0x5ef4/0x5ef5`、`0x5ef6/0x5ef7`、`0x5ef8→0x28cb`、`0x5ef9/0x5efa`、
  `0x5efb/0x5efc`）：协议/入口可确认但配表仅 `xml/halls` 8 条展示字段，缺馆主/
  首席弟子/学徒跨角色占位、挑战与每日收益数值、战斗门槛/强化队伍及
  `PM_LeagueContestManager` 赛季前置（该 owner 全部仍是 generated stub），无法
  形成真实状态/扣费/奖励闭环，移入 §6 延期冻结（无代码/schema 改动，
  `vertical_slice` 572 / `persistence_check` 535 / `stub_report` 396/860 不变，
  见 `M18_GROWTH.md` §4.20）。切片 16 已完成 `PM_DoubleBattleManager` 双打联赛 10 条
  （`0x502a/0x52d3/0x52d8/0x52db/0x52dd/0x52df/0x52e1/0x52e3/0x52e7/0x52e9`
  与 sign 后推送 `0x52ec`，解析 `xml/doublebattle` 7 段位，schema v84 三表 +
  v83→v84 迁移，`vertical_slice` 6 步 + `persistence_check` phase 137 三条，见
  `M18_GROWTH.md` §4.19）。切片 15 已完成 `PM_SpecialTrainingManager` 精灵特训 5 条
  （`0x5bcd/0x5bcf/0x5bd1/0x5bd3/0x5bd5`，schema v83 四表 + v82→v83 迁移，
  `vertical_slice` 7 步 + `persistence_check` phase 136 五步，见
  `M18_GROWTH.md` §4.18）。A3b 跨服/登记项剩余 owner 已清零（`PM_ConquestManager` 19 条与
  `PM_GalacticaManager` 18 条分别于切片 58/59 冻结，A 口径内无下一候选 owner、
  活动/排行等非 A 口径另开清单；`PM_DojangManager` 4 条已由 M11 全部落地，切片 57 复核无桩；
  冒险（`xml/functions:90` type 303「冒险」）`PM_LayerDungeonUnit` 1 条已在切片 56 冻结，
  登录页演示战/新手引导（`PM_GuideFightManager` 1 条）已在切片 55 冻结，
  匹配准备室（`PM_MatchManager` 2 条）已在切片 54 冻结，
  新世界/迷宫（`PM_MMOCampaignManager` 5 条）已在切片 53 冻结，
  组队系统（`TK_GroupData` 12 条中切片 16 已落地 3 条，余 9 条）已在切片 52 冻结，
  阿努比斯之门（`PM_AlubsManager` 28 条）已在切片 51 冻结，
  联盟大赛（`PM_LeagueContestManager` 13 条）已在切片 50 冻结，
  至尊杯（异星战场决赛）`PM_LastAlienWarDataManager` 7 条已在切片 49 冻结，
  跨服竞技场（type 817）`PM_WorldPVP8RanksManager` 11 条已在切片 48 冻结，
  领域大师赛（道馆竞技 type 815）`PM_PVP8RanksManager` 10 条已在切片 47 冻结，
  3V3 积分赛 `PM_3v3MatchInterface`/`PM_3v3ReportUnit` 余量 7 条已在切片 46 冻结，
  `PM_PerfectRaceInterface`（华丽大赛旧实现）已在切片 45 冻结，
  `PM_WorldKingInterface`（异星战场 type 207）已在切片 44 冻结，
  `TK_UnionChapterData`/`TK_UnionWarDataManager` 已在切片 43 冻结，
  暗影竞技场（规则 10001）已在切片 42 冻结，无尽深渊 type 203 已在
  切片 41 冻结；`PM_BountyManager` 已在切片 21 实现赏金 5 条；
  `TK_NodeHuLao` 旧活动直接忽略）；3v3 10 条（切片 18 的 3 条展示 +
  切片 46 的 7 条余量）、领域大师赛 10 条（切片 47）、跨服竞技场 11 条（切片 48）、至尊杯 7 条（切片 49）、联盟大赛 13 条（切片 50）、组队系统余量 9 条（切片 52）、新世界/迷宫 5 条（切片 53）、匹配准备室 2 条（切片 54）、登录页演示战 1 条（切片 55）、冒险完美奖励 1 条（切片 56）、冒险 Boss 奖励信息 1 条（切片 57）、征服之岛 19 条（切片 58）与卡拉狄加 18 条（切片 59）均已登记 §6 延期。
- **A3b-core**：主线/副本/道馆/竞技场/PVP/世界 Boss，以及 3v3、双打、
  largefight、WorldKing、公会战、xbattle/mbattle、爬塔、极限战等可进入玩法，
  按“能进入 → 能打 → 能结算 → 能回放/持久化”收口；
- **延期**：跨服征服/卡拉狄加、活动小游戏、纯排行展示、已登记不可达项
  （M36/M40/110 等）。

估算：A3b-core 约 **35–55 个切片 / 28–45 人日**；若把活动小游戏/排行展示
也全部纳入，再增加 **30–50 个切片 / 25–40 人日**，不符合“最小闭环”建议。

## 4. A4：经济闭环与端到端验收

- 背包/邮件/商店/抽卡/任务/分解/合成/出售/奖励回流的既有断言回归；
- 新号闭环：登录 → 获取精灵/装备 → 养成 → 编队 → 战斗 → 结算/掉落 → 再养成；
- SIGKILL/重启/旧库迁移；
- arm64 原客户端回归，服务端日志确认无 A 口径 stub 命中。

当前状态（2026-12-28）：
- **新号闭环 + SIGKILL 已落地**：`persistence_check.py` phase 139（`2ad3514`）覆盖
  login → 免费抽精灵/装备 → `cs_ger_standup` 上阵 → 经验果 → 副本 30001/30002 →
  `cs_battle_star_reward` 星箱 → 商店购买（扣 500 金币）→ 训练师/精灵装备 →
  强化（扣 13 金币）→ 再战；SIGKILL 后断言 currencies、精灵等级/经验、编队、
  `item_equip`、`item_level`、`dungeon` 剩余次数 28、星箱 bitmask、`user_version=86`
  与数据库行数全部保留（phase 139 时为 `persistence_check` 543 PASS，整理期补至 550 PASS）。
- **arm64 原客户端回归已跑通新号闭环**：在 schema v86 fresh DB + 临时服务
  （12462）上，用原客户端 `build/libgame_fix28.so` 与 `m5_launch.sh` 进入主城
  （`M5 PASS (error get=0)`），跳过引导后完成免费扭蛋 5 连（`0x2ef1` id=1，
  `reward_type=7 reward=3023`）与第 1 章副本 30001 战斗（2 回合 3 星，exp=12、
  gold=12），结算回详情后星数 3/6、金币 12、能量 119/120；服务端日志 548 请求 /
  226 个不同命令 / 100 个命中已实现 handler / 113 个命中既有桩（活动、排行、
  展示等，新号闭环链路请求全部为真实 handler，无 stub 命中）。
- **注意**：`m5_launch.sh` 的强制 loading 路径不发 `cs_account_login`，fresh DB
  需先经协议登录创建角色，`EnsureRoleBound` 才能把客户端会话绑定到角色；这属于
  测试工具强制路径约束，不是生产登录流程缺陷。
- **回归覆盖审计已完成**（2026-12-28）：各 A4 领域的代表断言如下，均为
  既有回归覆盖，不重复新增同类断言；新增测试仅补近版本迁移组合缺口：

  | 领域 | `vertical_slice` 代表覆盖 | `persistence_check` 代表阶段 |
  |---|---|---|
  | 背包/装备/物品 | `cs_item_*` / 装备穿戴强化 / 背包刷新块 | phase 8 / 59 / 71 / 86 / 90–122 |
  | 邮件 | `cs_mail_*` 收发/批量领取/删除块 | phase 8 / 18 / 19 |
  | 商店 | `cs_shop_*` 金币/钻石/竞技场商店块 | phase 8 / 17 / 58 / 139 |
  | 抽卡 | `cs_box_*` 免费/付费/旧版/传奇扭蛋块 | phase 47 / 48 / 54 / 56 / 139 |
  | 任务 | `cs_task_*` / 活跃度箱 / 日常计数块 | phase 27 / 28 / 29 / 31 / 64 / 76 |
  | 分解 | `cs_item_decompose*` / 分解炉块 | phase 59 |
  | 合成 | `cs_combine_*` / 随机/72专场/批量/mega/进化块 | combine SIGKILL 回归块 + phase 106 / 107 |
  | 出售 | M51 `cs_item_sell` / `cs_ger_sell` 块 | phase 86 |
  | 奖励回流 | 战斗结算/星箱/任务/邮件领取块 | phase 5 / 27 / 139 |
  | SIGKILL/重启 | `persistence_check` 各阶段 | phase 8 / 11–14 / 17 / 47 / 79 / 86 / 139 / 140 等 |
  | 旧库迁移 | `LEGACY_SCHEMA` + 各版本回拨 fixture | phase 6 (v1) / 79 (v54/v85) / 138 (v84) / 140 (v84→v86) |

- **近版本迁移 fixture（phase 140）已补**：以 phase 139 的新号经济状态为样本，
  仅删除 v85 `role_bounty_*` 三表与 v86 `medal_progress` 并回拨
  `user_version=84`；重启后断言 v84→v86 连续迁移到 86、四张表重建、
  `medal_progress` 归零（迁移前累计 1242），且 A4 角色的 `role`/`item`/`ger`/
  `item_equip`/`item_level`/`role_formation`/`dungeon_clear`/`dungeon_attempt`
  行与协议快照完全保留。`persistence_check` 因此升至 543 PASS，后续整理期 phase 141
  再补 7 条写状态命令的 SIGKILL 断言，当前为 550 PASS。
- **A4 完成状态**：四项要求均有协议、持久化、SIGKILL、旧库迁移与 arm64 证据；
  剩余仅按新证据触发的独立 bugfix/回归，不再新增 A4 切片。

估算：**3–5 个切片 / 5–8 人日**。

## 5. 合计与退出线

| 工作包 | 切片估算 | 人日估算 |
|---|---:|---:|
| A0 冻结清单 | 1 | 0.5–1 |
| A1 装备/物品 | 7–10 | 5–8 |
| A2 精灵/角色养成 | 12–16 | 8–12 |
| A3a 战斗引擎残留 | 3–5 | 4–7 |
| A3b 核心战斗模式 | 35–55 | 28–45 |
| A4 经济/E2E/arm64 | 3–5 | 5–8 |
| **合计（A 口径）** | **61–92 个切片** | **约 50–80 人日（8–13 周）** |

整理期另计：服务端拆分 `world.cpp`（约 2.35 万行）/统一约定 +
客户端逆向资料整理，约 **16–28 人日（3–6 周）**。

**退出 A 口径的硬条件**：上表 A1/A2/A3a/A3b-core/A4 全部有协议+持久化+入口证据；
`stub_report` 在 A 口径范围内的剩余项只能落在本文明确的“延期/不可达/死协议”清单内
（清单之外的非 A 长尾协议不在本条件内）；所有 A 项通过后，才进入代码整理期。

## 6. 延期 / 不可达 / 死协议清单（A 口径不实现）

- 卡拉狄加 `PM_GalacticaManager` 18 条
  （`0x3c8d..0x3cc5`，切片 59 冻结；`xml/functions:120` type 707「卡拉狄加」、
  `xml/courtmoudle:65` 入口，10V10 跨服战场，1 人单排或 2～5 人队长报名）：
  - 入口/可达性：`xml/functions:120` type 707 `level=50 vip=1`（`:144` restrict
    同步）、`xml/courtmoudle:65` 入口 `obj_entrance_galatica.ccbi` unlocklv=50、
    `xml/function_rule:48` 规则为 10V10 跨服战场 / 1 人单排或 2～5 人队长报名 /
    每日 1 次免费 + 购买 3 次 / 30 分钟 / 2 复活点 + 7 资源舰（1 母舰/2 巡洋舰/
    4 驱逐舰）/ 送达得分 300·180·60 + 击杀 1 分 / 500 分或时间到分高者胜 /
    30 秒复活 / 购买次数下月清零 / 永久飞机改造槽。`PM_FunctionManager::taskFunctionJump.c:1201` 对 `param_1 == 0x2c3`(707) 调
    `PM_LayerUnionPlaneSign::onGalaticClick @0x0197c69c`，校验 restrict 后发
    `cs_galatica_info(0x3c8d)`，未 `getIsInReady()` 时再发
    `cs_galatica_war_base_info(0x3c9e)`，已就绪则开
    `PM_ReadyKarosAndGalaticaLayer::create(2)`（切片 54 匹配准备室，`0x520a`
    未实现）。`PM_FlyMain::onGalacticaClick`、`PM_LayerHome::onGalacticaClick`、
    `TK_SceneLoading::initDataOnFrame`、`PM_LayerGalacticaMain::onEnter` 与
    `PM_LayerGalaticaChat::goLayer` 也发 info/war_base_info；`onStartMatchClick`
    发 `sign(0x3c8f)/unrequest(0x3cbb)/self(0x3ca0)`，`goBuy` 发 `buy(0x3c91)`；
    `Open::onOver` 发 `self(0x3ca0)`，`Open::onServerMsgRecv` 收 `0x3ca1` 后创建
    `PM_LayerGalacticaMain`。其余发送点均在战场/聊天 UI（`mov←onGoClick`、
    `mov_in←onEnterClick`、`attack←onFightClick`、`dtl←onLookClick`、
    `mov_stop←onStopClick`、`replay←rePlay/onCheckClick`、
    `reborn←onRebornClick`、`talk←onCommitClicked`、`get_talk←initDataOnFrame`、
    `get_rank←onReportClick`、`use_plane_skill←ccTouchEnded`、
    `use_plane_laser←checkTargetCurrentPos`），依赖收到 `0x3c9f`/`0x3ca1` 后的
    战场状态。
  - 线序与协议缺陷：`PM_GalacticaManager::onServerMsgRecv @0x013c2e1c` 消费
    0x3c8e/0x3c90/0x3c92/0x3c93/0x3c9c/0x3c9f/0x3ca1/0x3ca3/0x3ca5/0x3ca6/
    0x3ca8/0x3caa/0x3cac/0x3cae/0x3cb4/0x3cb6/0x3cb7/0x3cb8/0x3cba/0x3cbc/
    0x3cbe/0x3cc0/0x3cc2/0x3cc3；`PM_LayerGalacticaMain` 另分派
    0x3c9f/0x3ca3/0x3ca6/0x3ca8/0x3caa/0x3cac/0x3cb8/0x3cc1/0x3cc3/0x3cc4，
    `PM_LayerGalaticaChat` 分派 0x3c9c/0x3c9f/0x3cb6/0x3cb7/0x3cb8，
    `PM_LayerGalacticaSign` 分派 0x3c90/0x3c92/0x3c93/0x3c9f/0x3cbc 与准备室
    0x520a/0x520e/0x5214。`sc_galatiac_info @0x013bd1ec` 读
    `u16×4 + u16 count×u32 + u32 + u8 + u32`；`sc_galatica_self @0x013c2c48`
    读 `PM_Galactica_Player_s::create` + `u16 count×PM_Carlos_BaseSkill`；
    `sc_galatica_war_base_info @0x013c2754` 读 `u8 status`，status==1 时清空
    三容器并读 `u32 + u16×4(速率/10)` + `u16 count×Res` + `u16 count×Player` +
    `u16 count×Home` + `u32×2` + `u16 count×Bomb`；`sc_galatica_update
    @0x013c1a24` 读 `u16 count×Player_s + u16 count×Mine_s`；
    `sc_galatica_attack @0x013bef60` 与 `sc_galatica_replay @0x013bf30c` 在
    status 1/2 时读 `u16` 后读完整 `TK_NetStructFight::sc_fight_request` 并切
    入战斗回放；`dtl`/`get_rank` 的函数体是空实现，实际由 Main/Chat 层读
    Fairy/Replay_Dtl/Rank_Dtl（`u32 roleID,u32 serverID,u16 level,u16 score,
    u16 kill,String name,u8 type`）列表。`protocol.yaml:3504-3665` 缺陷：
    `info`/`dtl`/`get_rank` 记空应答但客户端盲读变长列表；`self` 只记 `u16`；
    `attack/replay` 只记 `u8,u16`，漏 `sc_fight_request`；`war_base_info` 漏四
    段变长记录；`mov/mov_in/attack` 参数类型记成 `signed char`/`int`（实写
    u8/u32,u32,u8）；`use_plane_laser` 记空请求/应答（实写
    `u16 count+count×(u32,u32)`，期望 `0x3cc6` 但 manager 未注册）；`0x3cb2
    talk` 期望 `0x3cb7` 非 +1，`ResponseCommandFor` 未映射，generated 按默认
    +1 会发 `0x3cb3`。未单列推送：0x3c9c `{u32,u32}`、0x3ca6
    `{u16 count×{u8 homeID,u16 length+length×u8 mineIDs}}`、0x3cb8 end_war
    （清标志）、0x3cc1 `{u32,u32,u8}`、0x3cc2 `{u16,u32,u32,u8}`、0x3cc3
    bomb_new、0x3cc4 `{u32×4,u8}`。
  - 配表缺口：`xml/item/galacticamine` 仅 14 个终点模板（我方/敌方各 7，贴图/
    坐标）与 3 个资源舰类型（大/中/小，speed 40/60/80），无每场 7 舰实例/得分/
    携带量/停机坪/航线/复活点/守军/BOSS/计时/结算表；`xml/reward` 无
    `function_type=707`；`xml/email_system:134-137` 仅 1105-1108 胜/平/负/挂机
    荣誉战报文案；`xml/item/item:8611` 20040 荣誉；`xml/task:1413-1417`、
    `:1509-1513` 的 40053/40071 以 `condition type="901"` 记「参与卡拉狄加1次」，
    奖励 20038×10 + 20040×1000，但无 sign handler，`world.hpp:2589-2590` 注释
    条件 901 保持 0；缺匹配池/赛季/每日价格/荣誉公式/荣誉商店清单。
  - 服务端/schema：`src/world.cpp` 无 `0x3C8D..0x3CC6` 路由/推送，`world.hpp`
    仅注释，schema v86（93 张业务表）无 galactica 表/列，`vertical_slice.py` 与
    `persistence_check.py` 零命中；`generated_handlers.cpp:5255-5442` 18 条
    全为 printf/写零 stub（`info/dtl/get_rank` 不写 out），注册
    `:17984-18001`，总基线 1256/401/855；10V10 跨服匹配、双 10 人阵营、资源舰
    归属/停机坪/人数驱动移动/实时战斗同步与赛后荣誉邮件无单机单账号权威来源，
    `PM_Carlos_*` 为共享线结构而非已实现的 `PM_KarosManager`，18 条保留
    generated stub 登记本清单，不写空 handler。
- 征服之岛 `PM_ConquestManager` 19 条
  （`0x53fd..0x542e`，切片 58 冻结；`xml/functions:124` type 728「征服之岛」、
  `xml/courtmoudle:67` 入口，10V10 跨服战场，1 人单排或 2～5 人队长报名）：
  - 入口/可达性：`xml/functions:124` type 728 `level=70 vip=1`（`:148`
    restricts 同步）、`xml/courtmoudle:67` 入口 `obj_entrance_conquest.ccbi`
    unlocklv=70、`xml/function_rule:82` 规则为 10V10 跨服战场 / 每日 1 次免费 +
    钻石购买 3 次 / 30 分钟 / 双方 BOSS / 7 据点 6 属性 / 3 据点状态 / 30 秒复活 /
    邮件荣誉与荣誉商店。`PM_FunctionManager::taskFunctionJump.c:1171` 对
    `param_1 == 0x2d8`(728) 调 `PM_LayerUnionPlaneSign::onConquestClick
    @0x0197c350`，该函数校验 restrict 等级与 `getHasShow()` 后发
    `cs_conquerisland_info(0x5401)` + `cs_conquerisland_war_base_info(0x5406)`；
    `PM_FlyMain::onConquestClick` 与 `TK_SceneLoading::initDataOnFrame` 也发；
    `onStartMatchClick` 发 `sign(0x53fd)/unrequest(0x5403)/self(0x541e)`，`goBuy`
    发 `buy(0x53ff)`。其余发送点在战场/聊天/据点 UI
    （`role_dtl←onLookClick`、`centre_dtl←ticktime/upDatePlane/goInRes/onEnterClick`、
    `move←onGoClick`、`stop/attack←onStopClick/onFightClick`、
    `centre_occupy←onRabClick`、`reborn←onRebornClick`、`replay←rePlay/onCheckClick`、
    `get_rank←onReportClick`、`talk←onCommitClicked`、`use_plane_skill←
    NodePlaneSkillButton::ccTouchEnded`、`use_plane_laser←checkTargetCurrentPos`），
    都需先由跨服匹配推送战场状态（`0x5407 war_base_info` / `0x5418 update_war`
    等），单服单账号没有对手/队友/据点/BOSS 输入源。
  - 线序/客户端消费：`PM_ConquestManager::onServerMsgRecv @0x01327974` 消费
    0x53fe/0x5400/0x5402/0x5404/0x5405/0x5407/0x5409/0x540b/0x540d/0x540f/
    0x5411/0x5413/0x5415/0x5417/0x5418/0x541f/0x5421/0x5425/0x5426/0x5427/
    0x5429/0x542b/0x542c；`PM_LayerConquestMain/Res/Chat/Sign/Open` 另分派
    0x5409/0x540b/0x540f/0x5411/0x5413/0x5417/0x5418/0x541f/0x5421/0x5426/
    0x5427/0x542a/0x542c/0x542d。核心结构：`sc_conquerisland_war_base_info
    @0x01326a74` 先 `u8 status`，status==1 时清空三容器并读 `u32 timeEnd +
    u16×4(速率/10)`，再依次读 `u16 count×Center / Player / Boss / Bomb`
    （`PM_ConquestCenter::create` u8×5 + u16×2(血量/10) + u32 ownSec；
    `PM_ConquestBoss::create` u8 + u16×6 + u64 hpMax/hp + u16 level + u8 type；
    `PM_ConquestPlayer::create @0x01326410` 含 serverID/roleID/String name/
    roleLevel/fly/u128 fightPower 及技能 Rb_tree）；`sc_conquerisland_self
    @0x01326f54` 直接 Player::create + `u16 count×PM_Carlos_BaseSkill` 并设
    myType；`sc_conquerisland_info @0x01321308` 为 `u16×5（times/leftBuyTime/
    count 等）+ count×u32 + u32 winNeedGas + u8 + u32`；`sign` 为 `{u8,u32}`，
    `buy` 为 `{u8,u16,u16}`，`update_war` 为三段 `u16 count` 增量；
    `get_talk/talk` 复用 `PM_Carlos_Talk::create`，rank 列表复用
    `PM_ConquestFightRank::create`。`protocol.yaml:1659-1830` 收录 19 条但有误：
    `attack` 记 int,int,signed char 实为 u32,u32,u8；`move/centre_dtl/
    centre_occupy` 记 signed char 实为 u8；`use_plane_laser` 记空请求/空应答，
    实写 `u16 count + count×(u32,u32)` 且期望 `0x542f`；`info` 漏 `count×u32`，
    `self` 只记 u16，`war_base_info` 只记 10 标量漏 4 段数组；
    `use_plane_skill` 两 u32 顺序相反；`0x5423 talk` 期望 `0x5427` 非 +1，
    `ResponseCommandFor` 未映射，generated 会发 `0x5424`。生成桩
    `generated_handlers.cpp:2555-2770` 仅写零且 attack/move/centre_* 因 signed
    char 未解析不读入参，`ShouldAnswer` 默认放行，客户端盲读变量长结构会错位。
    推送类 `0x5405/0x5418/0x5426/0x542a..0x542d` 未在 protocol.yaml 单列。
  - 配表/闭环缺口：`xml/item/conquerisland` 只有 `<mines>` 顶层美术/血条资源属性
    与 7 个 `<mine>`（Id 1..7、islandResource/gerResource/resourceBg/mine_name），
    无坐标/半径/属性数值/守军/BOSS 编成；规则 728 的 6 种据点属性仅文本无 buff
    id/数值/范围；`xml/reward` 无 function_type=728 奖励；`xml/email_system:177-184`
    仅 1138-1141 胜/负/平/挂机文案（荣誉数由服务端填）；`xml/item/item:8611`
    有 20040 荣誉（荣誉商店货币）；`xml/growtask:1624-1639` 4 个 funtype=708
    征服之岛 BOSS 伤害任务无服务端进度来源。缺跨服匹配池/赛季/次数与购买价格/
    阵营与复活点/据点与 BOSS 数值/飞机平衡/回放/荣誉结算公式/荣誉商店清单。
  - 服务端/schema：schema 仍 v86（`repository.cpp:75`，93 张业务表，末张
    `medal_progress`）；无 conquest 表/角色列，`world.cpp` 无 0x53FD..0x542E
    路由与任何推送，`world.hpp` 无相关常量，`vertical_slice.py`/
    `persistence_check.py` 零命中；19 条全部 generated stub（总基线 1256 命令 /
    401 implemented / 855 stubs）。跨服 10V10 需匹配服、双 10 人阵营、共享据点/
    双方 BOSS 血量/30 分钟计时、实时移动/攻击/占领/技能同步与赛后邮件，单服
    单账号无法构造权威状态；19 条保留 generated stub，不写空 handler。
  - 注：`PM_ConquestManager` 复用的 `PM_Carlos_*` 只是跨服战场通用线序/表现对象，
    与已实现单机 Karos（`PM_KarosManager` 22 条）不同，不能复用 Karos 单机状态
    冒充 10V10 战场。

- 冒险 Boss 奖励信息 `PM_AbsolvedInterface` 1 条
  （`0x27f3 cs_battle_get_boss_reward_info` → `0x27f4`，切片 57 冻结；type 303
  「冒险」当前界面类，区别于切片 56 的旧 `PM_LayerDungeonUnit`）：
  - 入口/可达性：`xml/functions:90` type 303「冒险」由
    `PM_FunctionManager::init` 注册为 `PM_AbsolvedInterface`，
    `createFunctionDialog` 构造 `PM_LayerAbsolvedIland`；
    `cs_battle_get_boss_reward_info @0x012886d8` 在
    `reverse/code/index.jsonl` 中 `callers=[]`、全库 readable 无调用点。
    Boss 宝箱真实入口 `PM_NodeAbsolvedIland::onBossBoxClick` →
    `onBossBoxCommit` 与 `PM_LayerDungeonUnit::onBossBoxClick` →
    `onBossBoxConmmit` 都只发 `0x27f1 cs_battle_obtain_boss_reward`，从不发
    `0x27f3`；客户端 `initBossBoxReward` 直接读取本地
    `xml/chapter/boss_reward.xml`，不依赖该请求。
  - 线序/客户端消费：请求写
    `{u8 0,u16 0x27f3,u8 param1,u16 param2,u16 param3}`，期望 `0x27f4`。
    `PM_NodeAbsolvedIland` 构造函数注册 `0x27f4` 响应对象，其
    `onServerMsgRecv @0x01a2d284` 的 `0x27f4` 分支读
    `u8 status + u8 skipped + u16 chapterId`；status 4/5/6 且 chapterId 等于
    节点 `+0x268` 时写 `+0x288` 并切换宝箱按钮显示，其他值无操作；
    `PM_AbsolvedInterface::onServerMsgRecv` 没有 `0x27f4` 分支。
    `protocol.yaml:444-449` 记三字段请求但 `response_fields: []`，未收录
    `0x27f4` 布局；`generated_handlers.cpp:644-656` 读参数后不写 `out`，
    `:17646` 注册；`ShouldAnswer` 默认放行、应答 cmd 按 `+1` 推成空体
    `0x27f4`，客户端该分支盲读三字段，若触达会读未初始化栈值。
  - 配表/闭环缺口：`xml/chapter/boss_reward` 有 190 个 `<bossreward>`
    （190 个 `<dungeon>`、765 条 `<reward>`，覆盖 chapterID 1001..3090），
    客户端与 `Catalog` 都解析为章节 Boss 宝箱奖励，没有独立的 Boss 奖励信息
    配表。服务端 `0x27d9→0x27da` 已按
    `BossRewardClaimed(chapter) + DungeonStars(boss_dungeon_id)` 每章下发状态
    4/5/6，`PM_ChapterInterface::setBossBoxState` 与
    `PM_NodeAbsolvedIland::setObject` 直接消费；领取
    `0x27f1→0x27f2` 已发奖并持久化 `chapter_reward.boss_claimed`
    （schema v7）。该查询没有独立状态/奖励来源，且无任何发送点，属死协议。
  - 服务端/schema：schema 仍 v86（`src/repository.cpp:75`，93 张业务表）；
    `src/world.cpp` 无 `0x27F3` 路由、无 `0x27F4` 推送，
    `vertical_slice.py`/`persistence_check.py` 对两命令零断言；1 条保留
    generated stub，不写空 handler。

- 冒险（`xml/functions:90` type 303「冒险」）完美奖励 `PM_LayerDungeonUnit` 1 条
  （`0x27e0 cs_battle_perfect_reward` → `0x27e1 sc_battlt_perfect_reward`，切片 56 冻结）：
  - 入口/可达性：`PM_FunctionManager::init` 把 type 303 注册为 `PM_AbsolvedInterface`
    → `PM_LayerAbsolvedIland`；`xml/courtmoudle` 无 303、`xml/function_rule` 无 303
    规则。章节节点 `PM_NodeAbsolvedIland::goAction` →
    `PM_ChapterInterface::onEntryClicked` → `0x27db cs_battle_info` →
    `sc_battle_info` → `enterChapter` → `PM_ChapterInterface::createFunctionDialog`
    可进入 `PM_LayerDungeonUnit`；但 `cs_battle_perfect_reward @0x0159a7b8` 在
    `reverse/code/index.jsonl` 中 `callers=[]`，全反编译代码无调用点，也不在
    `PM_LayerDungeonUnit::onResolveCCBCCMenuItemSelector`（仅 close/buyEnerge/
    charge/bossBox/preChapter/nextChapter/plotSkip）或
    `onResolveCCBCCControlSelector`（空）中；`onGetRewardClicked` 只发
    `cs_battle_star_reward`，`requestBattle`/`toFight`/`sc_battle_challenge` 均不发
    `0x27e0`，当前构建无发送路径。
  - 线序/客户端消费：请求写 `{u8 0,u16 0x27e0,u16 chapterId}`（`chapterId` 取
    `PM_ChapterInterface::getChapterId` 的 `+0x2c`），期望 `0x27e1`；
    `sc_battlt_perfect_reward @0x0159d864`（`onServerMsgRecv.c:259 case 0x27e1`）
    注销响应对象并读 `u8 status`：status 1 调 `showReward`、对
    `PM_BattleInfo::setPerfect(1)`（写 `+0x20`）并触发 `+0x210` 虚槽 `+0x428`，
    status 2/3 仅弹文本 `10000175/10000176`，最后 `goMessageShow`。
    `showReward @0x0159a904` 是 4 字节空函数；`PM_BattleInfo::getPerfect
    @0x01cc9684` 的 `callers=[]` 无读取者；且 `PM_BattleInfo::updateInfo
    @0x01cca0f8` 已从 `0x27dc sc_battle_info` 读取 `u8 perfect` 至 `+0x20`，
    `World::OnBattleInfo` 已下发 `ChapterPerfect`，
    本命令只是重复设置同一标志且无可观察效果。
  - 配表/闭环缺口：`xml/chapter` 只有 `chapter_<id>` 副本参数
    （`ID/Number/Name/costenergy/maxtimes/coin/exprole/expgeneral/dropitem1/
    dropitem2/boss_postion/addMorale/dungeon_icon/dungeon_level`）、`chapterlist`、
    `chapterreward`、`chapter_special`、`adventurelist`、`boss_reward`
    （按 `chapterID/dungeonID` 的 boss 宝箱奖励）与 `dungeon_box`；在
    `reverse/work/decoded_xb/xml/chapter`、`functions`、`function_rule`、
    `courtmoudle` 中检索 `perfect` 零命中，无完美奖励条件（无死亡/回合/通关要求）、
    奖励物品/数量、发奖次数或状态 2/3 触发配置；客户端 `showReward` 为空且无奖励
    读取，服务端按 `ChapterPerfect` 回 `status=1` 也无奖励可发、无状态可改。
  - 服务端/schema：schema 仍 v86（`repository.cpp:75`，93 张业务表）；
    既有 `dungeon_clear`/`dungeon_attempt` 只存副本通关星数/次数，
    `Role::dungeon_clears`/`dungeon_attempts` 与 `ChapterPerfect()`
    仅服务 `0x27db` 的 perfect 标志；`protocol.yaml:4827-4831`
    把请求/应答都记成空（`request_params: []`、`response_fields: []`，真实为 u16 → u8），
    `generated_handlers.cpp:7013-7019` 读零字段并返回 `true`，注册在 `:18121`；
    `src/world.cpp` 无 `0x27E0` 路由、无 `0x27E1` 推送，`ShouldAnswer` 默认放行会让
    generated stub 发出空体 `0x27E1`（客户端盲读 `u8 status`），
    `vertical_slice.py`/`persistence_check.py` 对两命令零断言。无可信单人单服闭环，
    1 条保留 generated stub，不写空 handler。

- 登录页演示战/新手引导 `PM_GuideFightManager` 1 条
  （`0x2722 cs_account_demo`，切片 55 冻结；期望 `0x2723` 为裸
  `sc_fight_request` 回放，客户端覆写 `sc_fight+0x1c=0x17` 进入
  `PM_LayerDoubleBattle` 演示战）：
  - 入口/可达性：无 `xml/functions` 类型，`PM_FunctionManager::init` 不构造；
    唯一发送点 `TK_LayerFirstLogin::toShowDemo @0x01dfe1b0` 固定发 `(1,0,0)`，
    仅由 `TK_LayerFirstLogin::AnimationCompletedCallback @0x01e08208`
    （`callers=[]`）调用；`init` 读取 `ccbfiles/gui_login_first.ccbi` 后未调用
    `CCBReader::getAnimationManager` / `setAnimationCompletedCallback`，
    `onEnter` 只注册 `loadingProgress` 观察者，`onExit` 清理的 `+0x200` 在
    构造函数清零、实际 `onAssignCCBMemberVariable @0x01dfd6c4` 反汇编只按
    成员名保存节点指针且从未写入 `+0x200`，当前构建无 `0x2722` 发送路径
    （死登录页残留）。
  - 线序：`cs_account_demo` 写 `{u8 0,u16 0x2722,u8 param1,u8 param2,u16 param3}`，
    客户端期望 `0x2723`；`PM_GuideFightManager` 构造时注册响应对象 `0x2723`
    → `onServerMsgRecv` → `sc_account_demo`，该函数直接调用
    `TK_NetStructFight::sc_fight_request`（裸 `structDatas`：`u16 fighterCount`
    + 战斗者记录 + `u32 actionCount` + 动作记录 + `u8 win`），再覆写
    `sc_fight+0x1c=0x17` 并以 `currentGuideIndex`(1) 进入
    `PM_LayerDoubleBattle::scene`；`protocol.yaml:4062-4066` 只列请求
    u8/u8/u16 且 `response_fields: []`，generated stub 返回空体，transport
    会发空 `0x2723`，而 `structDatas` 对首个 `ReadUINT16` 不判失败，空响应
    会按未初始化计数分配/循环，不能作为可接受回复。
  - 配表/闭环缺口：`sc_account_demo` 只读 guideIndex，请求三个字段不参与
    编成（`param1` 仅存 `+0xa4`）；配表只有 `xml/description/trspecail`
    （28 行专精文本）、`trspecail_character`（4×3 卡片）、`xml/ger_choice`
    （4 个初始精灵选项），`xml/doublebattle` 是 7 段位 PvP 奖励表；没有任何
    演示战队伍/属性/技能动作脚本/背景/胜负或战斗类型映射，服务端在账号登录与
    角色创建前也无真实角色可生成 `sc_fight_request`。`PM_LayerDoubleBattle::init`
    对 `0x17` 挂 `ccbfiles/obj_tutorial_skip_create.ccbi`，`onSkipClicked`
    按 guideIndex `1→TK_SceneRoleCreate::scene` / `2→PM_LayerSelectMonster::scene`，
    `delayOver` 只播登录 BGM 并置 `whenDelayOver`，无奖励/结算协议；
    `PM_GuideFightManager` 其余调用只做引导剧情/视频
    （`TK_ActionManager::playKillTheAnimation` 0xc9/0xcb →
    `playPlot`/`playVideo`）和角色创建专精展示，不提供演示战数据。
  - 服务端/schema：schema 仍 v86（93 张业务表），既有 `role.guide_state`（u16）只服务
    `0x2798/0x27A9/0x27AB` 新手引导标记，与 `0x2722/0x2723` 无关；
    `world.cpp` 无 `0x2722` 路由和 `0x2723` 推送，`generated_handlers.cpp:6024`
    读三字段后返回 `true` 且不写 `out`，`vertical_slice.py`/`persistence_check.py`
    对两命令零断言；无可信单人闭环，1 条保留 generated stub，不写空 handler。

- 卡洛斯/巨龙遗迹/卡拉狄加/双子匹配准备室 `PM_MatchManager` 2 条
  （`0x5211 cs_match_room_ready`、`0x5213 cs_match_room_exit`，切片 54 冻结；
  客户端期望应答 `0x520b/0x520e`，generated 应答 `0x5212/0x5214` 未注册或与
  推送 `0x5214 sc_match_room_close` 冲突；协议另漏记服务端推送
  `0x520a sc_match_room_init`、`0x520b sc_match_room_ready`、
  `0x520e sc_match_room_exit`、`0x5214 sc_match_room_close`）：
  - 入口：四模式 `xml/functions:118-121` type 703「卡洛斯」lv40 /
    704「巨龙遗迹」lv40 / 707「卡拉狄加」lv50 / 709「双子」lv60，
    `xml/functions:142-145` restrict，`xml/function_rule` 703/704/707/709
    均要求跨服 5–10 人匹配（1 人单排或 2~5 人组队）；`PM_MatchManager` 无
    独立 function type，不从 `PM_FunctionManager::init` 入口进入。主城
    `PM_FlyMain::on*Click` 与公会 `PM_LayerUnionPlaneSign::on*Click` 仅在
    对应模式 `isInReady==1` 时创建 `PM_ReadyDragonLayer` /
    `PM_ReadyKarosAndGalaticaLayer(0/2)` / `PM_ReadyTwinsLayer`；而四模式
    `setIsInReady` 置 1 的唯一调用点是 `PM_MatchManager::sc_match_room_init`
    （`0x520a`），现有服务端 Karos/Dragon 单机流程从不推送它；Ready Layer
    的 `OnReadyClick/OnCancelClick` 取的 roomID 默认 0，发送函数有
    `param_1 != 0` 守卫，无 `0x520a` 时两条请求根本不会发出。
  - 线序：`cs_match_room_ready` 写 `{u8 0,u16 0x5211,u32 roomID}`，期望
    `0x520b {u32 packedType>>28,u32 roleID}`（按 roleID 置成员 status=1）；
    `cs_match_room_exit` 写 `{u8 0,u16 0x5213,u32 roomID}`，期望
    `0x520e {u32 packedType>>28,u16 count,count×u32 roleID}`（对应模式
    roomID 清 0、命中成员 status=2；self 在列表则 isSign/isInWar/isInReady
    清零，否则 isSign=1、isInWar/isInReady=0）。`0x520a` 体为
    `{u32 packedRoomID(高4位 type,低28位 roomID),u16 count,count×{
    u32 roleID,u32 headID,u8 campID,u8 status,u8 sex,u8 title,u32 level},
    u32 roomEndTime}`（成员 16 字节），同时设对应模式
    isInReady=1/isSign=1/isInWar=0 并挂出准备室；`0x5214` 只读
    `{u32 packedType>>29}` 清 roomID。`protocol.yaml:5655-5669` 把两请求
    应答都写成 cmd+1 且 exit 仅记三个标量，漏 count 循环与四个推送。
  - 缺口：配表只有四模式级别/vip/规则文本，缺 roomID 打包、roomEndTime
    与超时、匹配服/跨服池/分组、阵营 campID 与成员 status 状态机、全员
    准备→开战、重连/重发、退出广播/房主转移、匹配失败重排、免费/购买次数
    扣除与 707/709 本体战斗结算；schema v86 共 93 张业务表仅有 `dragon`/
    `dragon_island`/`karos`/`karos_plane` 与 `DragonState`/`KarosState`
    单机状态，无房间/成员/队列/准备状态表，Galactica/Twins 无状态结构；
    `world.cpp` 无 0x5211/0x5213 路由与 0x520a/b/e/5214 推送，`vertical_slice.py`/
    `persistence_check.py` 对这些 id 零断言。单服单账号无法形成 `0x520a`
    房间与多成员准备/退出闭环，2 条保留 generated stub，不写空 handler。

- 新世界/迷宫 `PM_MMOCampaignManager` 5 条（`0x4331 cs_mbattle_info`、
  `0x4335 cs_mbattle_move`、`0x4337 cs_mbattle_do`、`0x4339 cs_mbattle_chapter`、
  `0x4340 cs_mbattle_back2city`，切片 53 冻结；应答 `0x4332/0x4336/0x4338/
  0x433a`，且 `0x4340` 期望 `0x4332`；客户端另注册 `0x433d/0x433e/0x433f`
  三条推送，`protocol.yaml` 未收录）：
  - 入口：`PM_FunctionManager::init` 以 type `0x333`(819) 注册
    `PM_MMOCampaignInterface`，`createFunctionDialog` 返回
    `PM_LayerMMoBigMap`（`gui_main_mmo.ccbi`），`onLoadingScene` 发
    `cs_mbattle_info`；配表 `xml/functions:53`（页建筑）type 819「新世界」
    level 80 vip=1 / `xml/courtmoudle:28` type 819「迷宫」unlocklv 80，
    无 819 的 `function_rule`，无专属解锁/消耗/掉落表。本 owner 运行期读
    `xml/rpgmap` 的 `rpgmaps/map_event/rpg_conversation/rpgicon/rpgtrainer/
    rpg_shield` 六表（101 章、2053 事件（类型 1 传送 228/2 奖励 331/3 宝箱
    615/4 NPC 442/5 战斗 437）、22 对话 58 plot 17 bt、170 图标、437 训练师、
    5 盾章 10000..10004）；`xml/campaign/*` 与 `xml/maze/*` 属其它 manager，
    `rpg_dungeon/map_reouse/map_10001/map_10002` 无客户端调用点且只覆盖个别
    章节。
  - 线序：`cs_mbattle_info` 空请求 → `0x4332 {u16 chapterID}+PM_MMO_Mov
    {u16 sx,sy,posCount,posCount×(u16 x,y),u16 ex,ey,u32 startSec,u16 macroSec,
    u8 state}`；`cs_mbattle_move` 请求就是完整 `PM_MMO_Mov`（`protocol.yaml`
    误记无参数）→ `0x4336 {u8 status}`（1 提交预测快照，否则回滚并重置目标）；
    `cs_mbattle_do {u32 eventID}` → `0x4338` 状态字节，status 1/2 战斗事件
    附带 `u8 + u16 rewardCount+PM_RewardInfo 行 + u16 flag + flag>0 的
    sc_fight_request`（战斗类型 0x1e），status1 传送由客户端按本地
    `nextChapterID` 续拉章节，status3 移除事件，>3 弹文本
    `0x15ef55c+status`；`cs_mbattle_chapter {u16 chapterID}` → `0x433a
    {u16 chapterID,u16 groupCount,groupCount×{u16 posX,posY,count,
    count×u32 eventID},u16 rewardGroupCount,rewardGroupCount×{u32 eventID,
    u16 rewardCount,rewardCount×RewardTempleteValue}}`（客户端按
    `pos/120` 建事件表；`RewardTempleteValue` 为 u8 kind 1..5 固定
    valueID 0x4e27/0x4e28/0x4e26/0x4e25/0x4e24 + u32 number，kind 6/7
    type 1/2 + u32(高 16 valueID/低 16 number)）；`cs_mbattle_back2city`
    实际空请求（`protocol.yaml` 误记 int）→ 客户端期望 `0x4332`；推送
    `0x433d` 同 `0x433a` 布局（增量事件/奖励，BigMap 延迟 0.1s `toUpdae`），
    `0x433e` 空载荷（重发 `cs_mbattle_info`+loading/禁触摸），`0x433f
    {u32 nextRefSec}`（同步服务器时间基准并自动发
    `cs_mbattle_chapter(current)`，`getNextRefSec` 无其它客户端调用点）。
  - 缺口：schema v86 共 93 张业务表无 MMO 章节/位置/移动/事件/奖励/冷却表；
    服务端无 `rpgmap` XML 解析；`map_event` 无 chapter 字段，缺初始章节/
    出生点/激活事件/传送落点/回城目标（含 `0x2715` 默认值不在 rpgmaps）、
    事件刷新与 `nextRefSec` 语义、type5 战斗 type30 编成/胜负结算、奖励
    type1/2 入包映射、移动路径校验与持久化；客户端网格来自章节 CCB 节点，
    无法由 rpgmap XML 复现。5 条是不可拆的单地图循环，故全部保留 generated
    stub，不写空 handler。

- 组队系统 `TK_GroupData` 余 9 条（`0x5015 cs_generalteam_create`、
  `0x5017 cs_generalteam_invite`、`0x501A cs_generalteam_invite_response`、
  `0x501F cs_generalteam_leaveteam`、`0x5021 cs_generalteam_disbandteam`、
  `0x5023 cs_generalteam_kick`、`0x5025 cs_generalteam_change_authority`、
  `0x5027 cs_generalteam_talk`、`0x502C cs_generalteam_change_teamtype`，切片 52
  冻结；同 owner 的 `0x502A cs_generalteam_info` / `0x52D3 cs_doublematch_lineup` /
  `0x52D8 cs_doublematch_update_lineup` 已于切片 16 按 solo 队落地）：
  - 入口是 `PM_FunctionManager::init` 硬编码 type `0x74` 的 `PM_GroupInterface`
    （`allowShow` 恒 1、`gui_team_entrance.ccbi` → `gui_main_team.ccbi`），
    `xml/functions:123/132` 的 type 715「双排」与 838「极限挑战」、
    `function_rule:66`（718）与 `:166`（838）均规定必须通过组队系统形成两人队；
    `PM_LayerGroupMain::OnDoubleClick`/`OnExtremeClick` 只有自身为队长且成员数
    `== 2` 才能发 `change_teamtype(1,2/3)`，退出仅允许 `2/3→1`。邀请/聊天可从
    `PM_NodeFriendInvite`、`TK_LayerChatBoard::onToTeamClick` 及
    `PM_NodeInvitedGroupUnit` 发起或响应。
  - 9 条请求均为请求 +1 应答，并带推送 `0x5019 sc_generalteam_invite_request`、
    `0x501D sc_update_generalteam_info`、`0x5029 sc_update_generalteam_talk`；
    线序已从 `reverse/code/readable/TK_GroupData/**` 反编译确认：
    `create {u32 targetRoleID,u8}`、`invite {u32 targetRoleID}`、
    `invite_response {u8 action,u64 teamID,u32 inviterRoleID,u8 teamType,
    u8 teamStatus}`（应答 `{u8 status,u64,u32,TK_GroupMember}`）、
    `leaveteam {} → {u8 status,u32 roleID}`、
    `disbandteam {} → {u8 status}`、`kick {u32 targetRoleID} →
    {u8 status,u32 operatorRoleID,u32 targetRoleID}`、
    `change_authority {u8 action(3/4/5),u32 targetRoleID} →
    {u8 status,u8 action,u32 operatorRoleID,u32 targetRoleID}`、
    `talk {String} → {u8 status}`、`change_teamtype {u8 oldType,u8 newType} →
    {u8 status[,u8 newType]}`；推送 `0x5029` 行体为 `TK_GroupMember+String`，
    `0x5019` 为 `TK_GroupMember+u8 teamType+u8 teamStatus+u64 teamID+
    u64 endTime`，`0x501D` 为 status 后接 teamType/teamID/leaderID/
    flag 列表与成员行。
  - schema v86 共 93 张业务表，无任何组队/成员/邀请/权限/聊天表；单服单账号无法
    形成第二成员、邀请推送与响应、权限移交、踢人/离队共享状态和聊天广播；
    为 solo 队伪造 type 2/3 或成员会破坏切片 16 的 solo `generalteam_info`
    语义，故 9 条保留 generated stub，不写空 handler。

- `0x4D61 sc_medal_task_progress` 剩余任务类型（type 2/4/5/6/7/8/11/12/13/16/18/19/20，
  共 21 行；M46g 收口冻结）：
  - 客户端 `PM_MedalManager/sc_medal_task_progress` 按 `type` 更新首个匹配任务，
    `PM_LayerMedalReward/onResetWnd` 对 `need <= progress && claimed != 1` 自动发
    `cs_medal_get`；服务端已对 type 17/21（万/亿伤害）接入真实 `medal_progress`
    累计并拒绝未达标领取。
  - 其余 type 分别对应修行/大冒险/友谊比拼/圣堂复刻/钓鱼/充值/糖豆红包/捕捉/
    时空要塞/消消乐/排位/世界 Boss 等系统，客户端无服务端累计点证据，且其中
    多项系统本体已在 §6 冻结或未建模；继续输出合成 `need` 以保持旧任务面板可领，
    不新增猜测性进度推送；待对应系统累计点有官方证据再接入。

- `0x2987 cs_item_compound`（`ItemManager`，切片 27 冻结）：
  - `ItemManager::cs_item_compound @0x1c942fc` 写 `{u8 0, u16 0x2987, u16 typeID}`，
    静态 callers=0；`onServerMsgRecv` 只注册应答 `sc_item_compound 0x2988`。
  - v9.7.1 `xml/item/item` 共 5,943 行，`ComposeItemID` 与 `ComposeNeedNum` 全部为 0；
    `sc_item_compound` 依赖的旧 Types 4..17/20..23/25..32 在配表中 0 行，客户端无入口
    可发出该请求，也没有可成立的合成扣除/返还分支。
- `0x298d cs_item_use_info`（`ItemManager`，切片 27 冻结）：
  - `ItemManager::cs_item_use_info @0x1c93e98` 无参写 `0x298d`，唯一调用点为
    `TK_SceneLoading::initDataOnFrame`；应答 `sc_item_use_info 0x298e` 仅按
    `{u16 count, count × (u16 itemTID, u8 lastTime)}` 覆盖客户端内存里的
    `PM_UseItemRule::lastTime`。
  - 客户端 `ItemManager` 构造时已由 `initUseItemLastTimes @0x1d991fc` 读取静态
    `xml/item/Item_UseTimes.xml`（15 行：id 20009..30012、type 1..7）；服务端没有
    per-role 使用次数/冷却字段，`cs_item_use 0x2979` 也不依赖或更新该值，确认无
    服务端覆盖需求；不写空 handler，保留 generated stub 仅返回 count=0。
- `0x48b5 cs_alphaGer_level_up`（`PM_AlphaGerManager`，切片 29 冻结）：
  - `PM_AlphaGerManager::cs_alphaGer_level_up @0x12ad69c` 写
    `{u8 0, u16 0x48b5, u64 param_1}`，期望应答 `0x48b6`；静态 callers=0，
    全 readable 仅见定义与 `RegisterProto`/`UnRegisterProto` 对 `0x48b6` 的注册，
    无任何 UI/启动/业务调用点。
  - `PM_AlphaGerManager::sc_alphaGer_level_up @0x12ade34` 仅读
    `u64` 到 `this+0x38`、`u16` 到 `this+0x42`，无消息/通知/`GerData` 修改，
    且 `this+0x42` 无 getter 或 UI 消费者；配表 `xml/alpha_ger_equip/alphager_exp`
    虽有 600 级经验，但本协议无材料/数量字段、无响应状态效果，无法形成真实升级
    扣费闭环。不写空 handler，保留 generated stub。

- `0x28f6 cs_ger_set_body`（`TK_GerManager`，切片 13 一并取证冻结）：
  - `TK_GerManager::cs_ger_set_body` 写 `{u8 0, u16 0x28f6, u64 gerUID, u8 body}`，
    静态 callers=0，无 UI/启动/业务调用点。
  - 同命令 id `0x28f6` 在 `protocol.yaml` 之外的客户端代码里实际由
    `PM_GerSkinManager::cs_ger_skin_select` 占用（`{u64 gerUID, u32 skinID}`，
    唯一入口 `PM_LayerGerSkin::onButtonClick1`），说明 `cs_ger_set_body` 是
    废弃/重编号残留，不能按 u64+u8 去实现；该 id 以皮肤选择语义为准。
  - `0x2900` 另被 `PM_GerSkinManager::cs_ger_skin_unlock` 复用，与已落地并
    按 `{u64 gerUID,u64 祭品,u32 itemID}` 实现的 `cs_ger_up_intelligence 0x2900`
    冲突；保留既有实现，不在同一 id 上叠加皮肤解锁语义，防止把真实请求误接到
    未证实的皮肤分支。切片 14 已把可达的皮肤解锁链路收口为 `cs_item_use`
    使用 Type-19 皮肤物品（本地 `xml/item/item` 无独立解锁次数/成本表，全部
    `Stack="1"`）→ 写 `role_ger_skin` + 推 `0x28d1`；`cs_ger_skin_unlock 0x2900`
    因 callers=0 与 id 冲突继续保持冻结。
- `Proto_soulEquip` 融合/洗练/重铸/萃取链 7 条（`0x60e1 cs_soulEquip_fuse`、
  `0x60e3 cs_soulEquip_fuse_commit`、`0x60e5 cs_soulEquip_item`、
  `0x60e7 cs_soulEquip_reforge`、`0x60e9 cs_soulEquip_refine`、
  `0x60eb cs_soulEquip_extract`、`0x60ef cs_soulEquip_refine_commit`，
  切片 9 冻结）：
  - 入口与线序：`PM_LayerEquipmentTrain::onChangeType` 在训练师装备页
    （`this[0x250]==4`）tab 8/9/10/11 分别进入 `enterSoulEquipFuse/Reforge/
    Refine/Extract`，创建 `PM_NodeEquipmentTrainFuse` 并调 `setData` 发
    `0x60e5 cs_soulEquip_item`。请求/应答字段可逐条确认：
    `0x60e1 {u64 mainUID,u64 materialUID}` → `0x60e2 {u8 status, ItemData
    ReadFromEquipSteam}`；`0x60e3 {u64 itemUID}` → `0x60e4 {u8 status,u64
    newUID}`；`0x60e5 {u64 itemUID}` → `0x60e6 {u64 itemUID,u16,u16}`；
    `0x60e7 {u64 itemUID,u16 bookItemID,u8 slot}` → `0x60e8 {u8 status}`；
    `0x60e9 {u64 itemUID}` → `0x60ea {u8 status,u16 count,count×{u8 slot,u8
    serverAttr,u32 value}}`；`0x60eb {u64 itemUID,u8 slot}` → `0x60ec
    {u8 status,PM_RewardInfo}`；`0x60ef {u64 itemUID}` → `0x60f0 {u8 status}`。
    客户端唯一加载的配表是 `Proto_soulEquip` 构造函数里的
    `PM_TableManager::load("xml/soulequip_book.xb", 0x55)`，`listMaterialReforge`
    也只按 table 0x55 取当前装备类型允许的 Type-119 词条书 ID。
  - 成本硬编码：`PM_NodeEquipmentTrainFuse::init(int)` 固定 mode 8/9/10/11 →
    cost item 0/12601/12603/12602（`showCost` 显示 `count/1`）：
    mode 9 reforge 每次消耗 12601（物品名“词条锁”，描述“暂时不用，别卖！！！”）
    + 1 本同类型允许的 Type-119 词条书；mode 10 refine 每次消耗 12603（赋灵砂）；
    mode 11 extract 每次消耗 12602（萃取之刃）；mode 8 fuse 的候选材料为
    `ItemManager::getSubDivisionArray(mainType)` 中同 Type 115..118 且非本体物品。
    这些消耗与模式绑定全部在客户端分支里，没有服务端配表/数量表。
  - 配表/数值缺口：396 张解码 xml 中只有 `xml/soulequip_book`（76 行
    `id/type/bookid`）涉及灵源装备；`xml/item/item` 仅 4 件 Type 115..118
    （7124..7127，各有两条基础 `<Attribute>`）、38 本 Type 119 词条书
    （12501..12538，Star 5/6/7 分组但全部无 `<Attribute>` 值）、3 个 Type 19
    操作消耗品（12601..12603）。没有任何表定义：词条属性类型/数值/浮动范围、
    随机池与权重、洗练/融合结果规则、可重铸次数（`0x60e6` 的两个 u16 与
    `showReforgeInfo` 仅显示差值）、萃取产物（词条书 ID/数量/品质）、融合/洗练的
    保存与提交语义。`PM_DataHelper::serverAttrToClientAttr` 只把服务端属性 id
    映射为显示 id，不带数值；客户端无对应词条书属性配置，且 `cs_soulEquip_refine`
    的回包属性列表与 `cs_soulEquip_extract` 的 `PM_RewardInfo` 均无服务端可推导
    来源。
  - 冻结结论：入口虽可达，但缺少数值/概率/产物/次数配表与成本服务端表，无法形成
    可验收的真实扣费与产出闭环；7 条全部不写空 handler，保留 generated stub 并
    登记延期。无代码改动、无 schema 迁移（仍 v77），`vertical_slice` 仍 547 PASS、
    `persistence_check` 仍 500 PASS、`stub_report --no-log` 仍 353/903。

- `PM_MapHallsManager` 道馆系统 9 条（`0x5eec cs_halls_badge → 0x5eed
  sc_halls_badge`、`0x5eee cs_halls_main_info → 0x5eef sc_halls_main_info`、
  `0x5ef0 cs_halls_fight_data_view → 0x5ef1 sc_halls_fight_data_view`、
  `0x5ef2 cs_halls_challenge → 0x5ef3 sc_halls_challenge`、`0x5ef4
  cs_halls_apprentice → 0x5ef5 sc_halls_apprentice`、`0x5ef6 cs_halls_job →
  0x5ef7 sc_halls_job`、`0x5ef8 cs_halls_fight_data_view_dtl → 0x28cb`、
  `0x5ef9 cs_halls_rank_list → 0x5efa sc_halls_rank_list`、`0x5efb
  cs_halls_reward_preview → 0x5efc sc_halls_reward_preview`，切片 17 冻结；
  重点取证 0x5eec/0x5eed 与 0x5ef4/0x5ef5）：
  - `0x5eec cs_halls_badge` 空请求；`sc_halls_badge` 清空
    `std::map<Halls_ID,u8>` 后读 `u16 count`，再逐条读 `count×u8` 并按 1..count
    插入。入口为 `PM_NodeBigZoomMapEntrance::onClick` /
    `PM_LayerBigZoomMapEntranceIntroduction::onClick` /
    `PM_FunctionManager::taskFunctionJump`(0x356) 进大地图；消费方是
    `PM_NodeBadgeDisplay::onResetWnd`（1..8 徽章节点显示）与
    `PM_LayerLeagueContestSign::onResetWnd`（`map::at(hallID)` 判断 8 馆报名状态）。
    该 map 唯一写入点是 `sc_halls_challenge 0x5ef3` 的 `{u8 badgeFlag,u8 hallID}`
    （`badgeFlag!=0` 时 `map[hallID]=flag`），故本命令只有读、没有独立可成立的
    徽章状态生产者。
  - `0x5ef4 cs_halls_apprentice(u8 hallID)`：客户端入口
    `PM_LayerHallsMain::onApprenticeClick → commitApprentice`，仅当 myJob 为无业
    或学徒且确认后发；`sc_halls_apprentice` 读 `u8 status`，`status<2` 读
    `TK_NetStructFight::sc_fight_request` + `PM_RewardInfo::create`，`status==1`
    再读 `u8 hallID` 并写 `myJob={hallID, jobType=2}`，2..8 仅
    `TK_Message::showMessage` 通用提示（无错误码语义）。主面板
    `PM_LayerHallsMain` 只能由 `sc_halls_main_info 0x5eef` 创建：
    `PM_NodeHallsEntrance::onEnterClick` 先发 `0x5efb`+`0x5eee` 且受
    `PM_LeagueContestManager+0x18 < 0xc` 闸门；`PM_HallsMainInfo` 必须携带馆主与
    首席弟子两份 `p_evilIrrupt_fight_player` 行。`protocol.md` 把 0x5ef5 简写为
    `u8,u8`，与反编译可变长布局不一致。
  - 同 owner 其余 7 条绑定同一跨角色玩法：`sc_halls_main_info` 回
    `u8 hallID,u8 challengeCount` + 两份玩家快照；`sc_halls_fight_data_view` 回
    `TK_DataTeamCompare`；`sc_halls_challenge` 按 `u8 status, u8 hallID?, u8
    fightType(1 馆主/3 大师姐)` 回战斗+奖励+`u8 badgeFlag,u8 hallID`；
    `sc_halls_job` 回 `u8 hallsID,u8 jobType`；`0x5ef8` 复用 `0x28cb` 他人队伍详情；
    `sc_halls_rank_list` 回两段 `u16 count + 玩家行`（学生榜/自己）；
    `sc_halls_reward_preview` 顺序回挑战奖励与每日奖励两份 `PM_RewardInfo`。
  - 配表缺口：唯一表 `xml/halls` 仅 8 个 `<hall>`（ID 1..8，`mapId/name/nameres/
    hallres/hallname/badge/badgeres/efcccb/bgpath` 全为展示字段）；`xml/function_rule`
    规则 859 只有中文说明（8 馆、挑战馆主得徽章、拜师打强化大师姐、馆主弱化
    99%..70%、每日 20:00 馆主/学徒收益），无结构化奖励/成本/门槛数值；
    `xml/dojangchapter`/`dojang_rank_reward` 属已落地的 M11 0x27f5..0x27fb 章节
    道馆，与本 owner 无关。缺馆主/首席/学徒玩家占位与轮换数据（由
    `PM_LeagueContestManager` 联盟大赛决出，而该 owner 全部仍是 generated stub）、
    挑战/拜师战斗队伍与门槛、每日收益邮件 1210/1211 金额、挑战/每日奖励明细。
  - 冻结结论：0x5eec 的徽章位与 0x5ef4 的战斗/奖励/拜师状态均无配表与跨角色状态
    来源，且前置依赖未实现的联盟大赛赛季；无法形成真实状态/扣费/奖励闭环。9 条
    全部不写空 handler，保留 generated stub；无代码/schema 改动（仍 v84），
    `vertical_slice` 仍 572 PASS、`persistence_check` 仍 535 PASS、
    `stub_report --no-log` 仍 396/860。

- `PM_3v3MatchInterface` 三条展示查询（`0x34bd cs_team_pk_info → 0x34c0
  sc_team_pk_close`（另 push `0x34be sc_team_pk_open`）、`0x34c6 cs_team_rank →
  0x34c7 sc_team_rank`、`0x34c9 cs_team_record → 0x34ca sc_team_record`，切片 18
  冻结）：
  - 入口为 function/court type 206（45 级）；`onLoadingScene`、主城入口
    `PM_NodeEntranceIndexUnit`、`PM_RefreshManager::function3v3` 与
    `createFunctionDialog` 发 `0x34db + 0x34bd`，面板页签 2/3/4 分别发
    `0x34c6/0x34cc/0x34c9`（10 秒节流）。`0x34bd` 的客户端应答 id 是非连续的
    `0x34c0`，同时存在主动 push `0x34be`。
  - 线序：`sc_team_pk_close(0x34c0)` = `u128 selfFightPower, u32 selfScore,
    u32 selfRank, u32 nextTimestamp, u16 memberCount, memberCount×
    PM_3v3MatchMember{u32 roleID,u128 fightPower,u8 sex,u8 title,u32 head,
    u16 level,string name,u8 vip}`；`sc_team_pk_open(0x34be)` = `u128
    selfFightPower,u32 selfRank,u32 selfScore,u8 refreshSelf,u8 refreshOther,
    u16 myCount+members,u16 enemyCount+members,u32 colosTime`；`sc_team_rank
    (0x34c7)` = `u32 selfRank,u16 count,count×PM_3v3RankMember{u32 roleID,
    u128 fightPower,u8 sex,u8 title,u32 head,u16 level,string name,u32 score,
    u32 rank,u8 vip}`（客户端读后反转数组）；`sc_team_record(0x34ca)` = `u16
    count,count×PM_1v3Record{u8 isWin,u32 time,string winName,string godName,
    u16 idCount,idCount×u64}`。`protocol.md` 0x34be 字段列表有误、0x34c0/34c7/
    34ca 未展开成员行，须以反编译 reader 为准。
  - `0x34c9` 是页签 4 的“他人战报”流（`PM_3v3ReportUnit::showPageOtherRecord`），
    u64 列表用于 `0x34d3 cs_team_fight_replay` 回放；页签 3 自己的战报是独立的
    `0x34cc → 0x34cd PM_3v3Record` 与 `0x34d5` 回放。
  - 配表缺口：`xml/3v3Match` 仅 3 个 Pileum/11 个 Background/3 个 Order 图片键，
    `PM_3v3MatchConfig` 只取排行角标与背景；`xml/function_rule` type 206 只有
    中文说明（45 级、2 天开放 1 天休、15 次每小时回 1、钻石买次数、KOF 残血
    保留、胜方金币经验、每击败 1 人 +1 积分、赛季末邮件发徽章、可拖拽顺序），
    无赛季 epoch、匹配/队伍规则、积分金币经验公式、排名奖励表或购买价格表；
    `xml/email_system` tid 1071 仅邮件文案占位，无奖励内容；`xml/role_vip_config`
    只有 `pvpteampkmax` 购买上限（0/3/5/…/35），无价格/数量；
    `xml/union/union_technology` 108000.. 只有“增加3V3积分赛金币产出”文字描述。
  - 状态缺口：`world.cpp` 的 `role_info` 字段 48/49/50（teamPkTimes/buyTimes/
    nextTimeTamp）恒为 0；`0x27b1/0x27b2 cs_role_teampktimes_info` 与
    `0x27b0 sc_role_update_teamPkTimes` 无实现/推送源，且 `cs_role_buy_energy`
    未特判 type 8（会被当作体力购买次数）；`PM_3v3MatchInterface` 其余写接口
    `0x34c1/0x34c3/0x34cc/0x34cf/0x34db` 与回放 `0x34d3/0x34d5` 均为
    generated stub，Role/repository/catalog 无 3v3 赛季/积分/排名/队伍/战报/
    回放存储。
  - 冻结结论：三条均为跨玩家 3v3 赛季与纯排行/他人战报展示查询，本地只能返回
    空表或编造数据，无法形成真实闭环；按规则不写空 handler，保留 generated
    stub 并登记延期。同 owner 其余 7 条写接口已在切片 46 一并冻结（见下条）。
    无代码/schema 改动（仍 v84），`vertical_slice` 572 / `persistence_check` 535 /
    `stub_report --no-log` 396/860 不变。

- `PM_3v3MatchInterface` / `PM_3v3ReportUnit` 余量 7 条（`0x34c1
  cs_team_refresh → 0x34c2 sc_team_refresh`、`0x34c3 cs_team_fight →
  0x34c4 sc_team_fight_result`（失败 `0x34d2`）、`0x34cc cs_team_self_record
  → 0x34cd sc_team_self_record`、`0x34cf cs_team_move → 0x34d0 sc_team_move`、
  `0x34db cs_team_new_status → 0x34dc`、`0x34d3 cs_team_fight_replay →
  0x34d4`、`0x34d5 cs_team_self_fight_replay → 0x34d6`，切片 46 冻结）：
  - 入口同切片 18（type 206/45 级，`xml/functions:80`、`xml/courtmoudle:6`）；
    触发点：`selfRefresh/otherRefresh` 发 `0x34c1`，`onFightClicked` 有次数时发
    `0x34c3`（否则 `cs_role_buy_energy(8)`），页签 3 发 `0x34cc`，拖拽
    `moveOver` 发 `0x34cf`，`PM_3v3ReportUnit::onReplayClicked` 按他人/自己战报
    发 `0x34d3/0x34d5`，入口/刷新/加载发 `0x34db`。
  - 线序：`0x34c2` = `u8 listType,u8 status,u16 count,count×PM_3v3MatchMember`
    （status=0 且 count>0 才替换 `+0x30/+0x38` 并扣刷新计数）；
    `0x34c4` = `PM_3v3GainResult{u8 isWin,u32 addCoin,u32 addExp,u32
    addScore,u32 oldRank,u32 newRank,u8 refreshSelf,u8 refreshOther}` +
    `u16+n×PM_3v3MatchMember2` ×2 + `u16+n×sc_fight_request`（`sc_fight+0x1c=0xb`）
    + `u16+n×PM_3v3MatchMember` ×2；`0x34cd` = `u16 + n×PM_3v3Record{u32
    time,u8 isWin,u32 addExp,u32 addCoin,u32 addScore,两段 u16+string 列表,
    u16+u64 回放 id 列表}`；`0x34d4/0x34d6` = `u8 status`，status=1 时
    `u16+n×sc_fight_request` + 两份 `u16+n×PM_3v3MatchMember2`；`0x34dc` =
    `u8 status` 置 `+0x58`；`0x34d0` = `u8 status`（0 才交换己方队列选中位置）；
    `0x34d1` 读 `u16` 存 `+0x5a`；`0x34d2` 读 `u8 1..4` 文案。请求
    `0x34d3/0x34d5` 的真实线序是 `u16 idCount + idCount×u64`。
  - 配表补充/更正：`xml/reward` 有 `function_type=206 reward_type=1
    main_title=排名奖励` 16 档（第1..9名及 10～20/21～40/41～70/71～100/
    101～150/151～200/201～10000），每档 20006/20039/20147/20148；
    `union_technology` 108000..108100 有 Addbuff Type 8（0→150→…→15000）
    但服务端无公式映射；`role_vip_config` 仅 `pvpteampkmax` 0/3/5/…/35；
    `email_system` tid 1071 仅排名/积分占位文案。仍缺赛季周期/匹配/3 人 KOF
    阵容/积分金币经验公式/刷新与购买价格/赛季发奖口径。
  - 状态：schema v86 无任何 3v3 状态；`world.cpp` role_info 字段 48/49/50 恒 0，
    `0x27b1` 仍 stub、无 `0x27b0` 推送，`cs_role_buy_energy` 仅特判 type 7；
    7 条 handler 全为 generated stub（`generated_handlers.cpp:487-588`，注册
    17632-17641），vertical_slice/persistence_check 零命中。跨玩家 3v3 赛季/
    匹配/战报回放闭环无法在单机单账号成立，7 条保留 stub 不写空 handler。

- `PM_AlubsManager` 阿努比斯之门 28 条（`0x3e1d cs_familycross_info → 0x3e1e`、`0x3e1f cs_familycross_sign → 0x3e20`、`0x3e23 cs_familycross_display → 0x3e24`、`0x3e25 cs_familycross_displayinfo → 0x3e26`、`0x3e28 cs_familycross_player_fly → 0x3e29`、`0x3e3b cs_familycross_war_info → 0x3e3c`、`0x3e3d cs_familycross_self_info → 0x3e3e`、`0x3e3f cs_familycross_drive_car → 0x3e40`、`0x3e41 cs_familycross_move → 0x3e42`、`0x3e43 cs_familycross_attack → 0x3e44`、`0x3e45 cs_familycross_city_dtl → 0x3e46`、`0x3e47 cs_familycross_site_dtl → 0x3e48`、`0x3e49 cs_familycross_fly_dtl → 0x3e4a`、`0x3e4f cs_familycross_be_driver → 0x3e50`、`0x3e52 cs_familycross_drive_car_stop → 0x3e53`、`0x3e54 cs_familycross_mov_stop → 0x3e55`、`0x3e56 cs_familycross_mov_back → 0x3e57`、`0x3e58 cs_familycross_reborn → 0x3e59`、`0x3e5b cs_familycross_replay → 0x3e5c`、`0x3e5e cs_familycross_own_site → 0x3e5f`、`0x3e60 cs_familycross_season_rank → 0x3e61`、`0x3e63 cs_familycross_seasoninfo → 0x3e64`、`0x3e65 cs_familycross_familyrank → 0x3e66`、`0x3e6c cs_familycross_battle_get_rank → 0x3e6d`、`0x3e6f cs_familycross_be_driver2 → 0x3e70`、`0x3e71 cs_familycross_self_car → 0x3e72`、`0x3e73 cs_familycross_use_plane_skill → 0x3e74`、`0x3e79 cs_familycross_use_plane_laser（期望 0x3e7a 未注册）`，切片 51 冻结）：
  - 入口：`xml/functions:23` type **726**「阿努比斯之门」（等级 30、VIP 1，
    `name_union_triple.png`），挂公会主面板 `TK_LayerUnionMain::init` 的
    `PM_NodeAblusEntry`（`ccbfiles/obj_function_entrance.ccbi`），显示受
    `PM_FamilyInfo::getIsHasUnion`/`PM_FunctionOperator::queryFunctionByType`
    控制；`xml/function_rule:80` 为完整中文规则，`xml/courtmoudle`/`activity`
    无 726 行。
  - 配表：`xml/reward:555-857` function_type 726/reward_type 2 共 3 个 mark
    （全体/会长/副会长）×14 档：全体发 20425/90/55/20044，会长发
    20425/20007/20006/21071，副会长同四物品；`xml/email_system:162-174`
    tid 1130..1136 单轮战报/赛季/职位/成员文案；`xml/item/ablusboat` 仅
    Id=1 滑翔机（speed60、maxmember4、nextid2、升级 20007×5000000 +
    20008×1000）；`xml/item/alubsiland` 7 mine×4 land 纯美术，客户端还读
    root born0..2 与 mine sborn0..2 但 XML 无此属性；`xml/airplane_skill/
    airplane_skill` 60 条四阶技能仅 id/name/icon/desc/passive/bufftype/
    skillcx/skillcd。缺报名/匹配/5 阶段时钟、浮空母舰解锁与编队参数、传送门/
    资源点坐标与数值、10000/30 分钟与驯化/复活秒数机读表、跨服公会榜与贡献
    排名发奖、邮件附件。
  - 线序重点：`info` = `{u8 status,u16 flag,if>0:u8×3 phase,u32×4 时间,u16
    familyCount,familyCount×{u16 familyID,String name}}`；`war_info` 为大包
    （u32 时间起头 + PM_AlubsBoatData/PM_AlubsRes/PM_Alubs_Head_des/
    PM_Alubs_Rank_Dtl/家族列表）；`city_dtl` = `{u8 cityID,u32 posX/10,u32
    posY/10,u16 boats,×{u8 boatNum,u8 boatType},u16 players,×PM_AlubsPlayerAireData,
    u16 res,×PM_AlubsRes(SerBuffer),u16 born,×{u8,u8 ownerType,u32 x/10,u32 y/10}}`；
    `site_dtl` = `{u8 resID,u8 ?,u32 posX/10,u32 posY/10,u16 players,
    ×PM_AlubsPlayerAireData,u8 ownerType,u32 ownSec}`；`self_info` =
    `PM_AlubsPlayerAireData(SerBuffer)+u16 skillCount+×PM_Carlos_BaseSkill`；
    `self_car` 为 `u8+u16 boatCount+船行（含成员 roleID 列表与 driver2）+
    u16 playerCount+×AireData`；`seasoninfo` = `{u8,u32 currentSeasonID,u16
    slotCount,×u32 seasonID}`；`season_rank`/`familyrank` 行体分别
    `PM_AlubsFamilyRank` / `PM_AlubsMemeberRank`；`battle_get_rank` 回
    `u16 count+×PM_Alubs_Rank_Dtl`（由 `PM_LayerAlubsChat` 解析）；`0x3e79` 请求
    `u16 count+×{u32 serverID,u32 roleID}` 期望 0x3e7a 但 manager 未注册。独立
    推送 `0x3e4b map_update`、`0x3e4c city_update`、`0x3e4d site_update`、
    `0x3e5d attack_update`、`0x3e69` Head_des（三族 familyID+serverID+count+
    total）、`0x3e75 transport_effect`（Iland 解析 `{u32 roleID,u32 ignored,u8
    familyType,u8 effectType}`，manager no-op）、`0x3e76 bomb_invalid`、
    `0x3e77 bomb_new`、`0x3e78` 光柱（`{u32 roleID,u32 serverID,u32 x,u32 y,u8
    mode}`）、`0x3e6e` 结算（`u16 count+×PM_Alubs_Rank_Dtl`）均由层与 manager
    并行消费；`protocol.yaml` 多处把嵌套对象/行体压平或留空，以反编译为准。
  - 状态与冻结结论：schema v86 无任何 familycross/阿努比斯之门表或角色列
    （`guild`/`guild_member` 为本服公会），`src/world.cpp` 无 0x3e1d..0x3e79
    处理，`vertical_slice.py`/`persistence_check.py` 零命中；28 个 handler 全为
    generated stub（`generated_handlers.cpp:1021-1377`，dispatcher 注册
    17673-17700）。跨服三方公会战报名/匹配/实时移动战斗与资源争夺/赛季跨服
    公会榜/贡献排名发奖无法在单服单账号形成真实状态与结算闭环，28 条保留
    generated stub、不写空 handler，移入延期；无代码/schema 改动，基线
    577/543/401-855 不变（仍 v86）。

- `PM_LeagueContestManager` 联盟大赛 13 条（`0x5e89 cs_leagueContest_info`、`0x5e8b cs_hall`、`0x5e8e cs_score`、`0x5e90 cs_score_fight`、`0x5e92 cs_score_refresh`、`0x5e94 cs_score_clear`、`0x5e96 cs_score_rank`、`0x5e98 cs_score_reward`、`0x5e9a cs_final`、`0x5e9d cs_fight_record`、`0x5e9f cs_season_rank`、`0x5ea3 cs_exchange_info`、`0x5ea5 cs_exchange`，应答 `0x5e8a/0x5e8d/0x5e8f/0x5e91/0x5e93/0x5e95/0x5e97/0x5e99/0x5e9b/0x5e9e/0x5ea2/0x5ea4/0x5ea6`，切片 50 冻结）：
  - 入口：`xml/function_rule:310` functionType **857**「联盟大赛：排位赛」
    与 `:324` functionType **858**「联盟争霸战」仅规则文本，`xml/functions`
    与 `xml/courtmoudle` 无 857/858 行；入口来自大地图动态事件 ID
    **0x358(856)**（`PM_LayerZoomBigMap::addClientEvent/dealDynamicEvent`
    调 `PM_LeagueContestManager::tryShowFunction`）与
    `PM_NodeLeagueContestEntrance`（`obj_league_competition_entrance.ccbi`），
    `PM_LayerLeagueContestSign::onHallClick` 设 `preFunctionId=0x358`。
    `showFunction` 按 stage 1→大厅、2→报名、其余→准备层；`PM_NodeHallsEntrance::
    onEnterClick` 按 `stage<12` 才发 `PM_MapHallsManager::cs_halls_reward_preview/
    cs_halls_main_info`；`PM_LayerLeagueContestPrepare::onScoreClick` 仅 stage==12
    发 score；`PM_LayerLeagueContestFinal` 用 stage 20..29/30..39/40..49 与
    21/22、31/32、41/42 切馆长/天王/冠军图。`initConfig` 返回 1，构造只写死
    `+0x3a=200`，`isOpen()` 恒 1，`isStageOver()` 比较 `+0x1c <= serverTime`。
  - 线序：`0x5e89→0x5e8a` 回 `u8 stage_raw`（raw<=0x8c 原值，raw>0x8c 用
    `(int8)raw+0x75` 拆 stage/sub）+ `u32 stageEnd,u32,u32,u8 prepPhase(+0x48),
    u8 scorePhase(+0x28)`，并置 `+0x94` stage 变化位；`0x5e8b→0x5e8d`（跳号）
    回 `u16 count+count×PM_LeagueContestPlayer` 写 `+0x50`（大厅 5 席：1 冠军+
    4 天王）；`0x5e8e→0x5e8f` 回 `u32 score,u32 cdEnd,u16 clearCost,u16,u16,
    u16 count(4)+count×player` 写 `+0x58`（score 层按 +0x38>=101 取
    `rankbattle_morescore_{value/10}.png`）；`0x5e90→0x5e91` 回 `u8 status,
    status==0: u32 delta,u32,u16,u16,sc_fight_request`；`0x5e92→0x5e93` 回
    `u8 status, status==0: u16 count+count×player`；`0x5e94→0x5e95` 回
    `u8 status, status==0: u32,u16`；`0x5e96→0x5e97` 无状态头，直接 self row+
    `u16 count+count×player`；`0x5e98→0x5e99` 回 `u16 count+count×{u16 begin,
    u16 end,PM_RewardInfo}`；`0x5e9a→0x5e9b` 回 `u8 stage_raw,u32 stageEnd,
    (u16+4×u8)×3,u16 count+count×player`（写 +0x3c/+0x40/+0x44/+0x70，13 席）；
    `0x5e9d→0x5e9e` manager 自身 4 字节空函数，决赛层独立解析 `u8 status,
    status!=0: sc_fight_request+String+String`；`0x5e9f→0x5ea2`（跳过
    0x5ea0/0x5ea1）回 `u16 groupCount+groupCount×{u8 tier,u16 playerCount+
    playerCount×player}`（+0x78 双层排序）；`0x5ea3→0x5ea4` 回 `u8 status(0→
    isChangeOpen),u16 count+count×{u16 id,u16 limit,u16 remain,String,
    PM_RewardInfo cost,PM_RewardInfo reward}`（+0x98）；`0x5ea5→0x5ea6` 回
    `u8 status, status==0: u16 id,u16 count`，冠军排位赛 UI 继续读尾段
    `PM_RewardInfo` 展示奖励；`onServerMsgRecv` 中 0x5ea4 分支无 break 落入
    0x5ea6。`PM_LeagueContestPlayer` 行 = `u16 rank,String name,u32 serverID,
    u32,u8 sex,u16 level,u32 roleUID,u128 fightPower,u32,u32`（客户端 +0x50
    self 标记不上线）。`protocol.yaml` 5088-5200 只有扁平字段，缺循环行体/
    嵌套 `PM_RewardInfo`/战斗帧/奖励尾段且 `fight_record` 记为 `[]`。
  - 配表缺口：仅 `function_rule` 857/858 规则文本（2 周一届跨服赛、排位
    20:00 开 50 分钟、初始 1000 分、4 同分随机对手、胜+100/败 0、3/6/10
    连胜×1.5/×2/×3、1 分钟 CD 可钻石清、1000 名榜+参与奖+前 8 晋级；争霸战
    10 分钟，上届冠军/天王+8 挑战者，3 阶段各 3 分钟准备自动战斗，冠军 2 倍
    全馆/天王 1.5 倍全馆/馆长 2 倍本馆+1 倍全馆每日收益，激活 8 徽章）；
    `xml/halls` 仅 8 条展示行（切片 17 已依赖）；`email_system` 1210/1211
    馆主/馆员每日、1212 天王每日、1213 冠军每日、1214 排位排名奖、1215
    参与奖、1240 赛季排名奖，均无附件映射；`item/item` 仅 20430 联盟金币
    (Type19)、20006 徽章、9231/9235..9241 联盟.*之心头像框 8 件(Type19)，
    32068..32075 Type90 徽章属领域大师赛；`reward` 无 857/858 档。缺两周赛程
    与 stage 全表、匹配区间/积分连胜公式/清 CD 价格、排名/参与/赛季奖与商城
    兑换表、前 8 晋级与争霸战自动战斗/换位/馆长候选、8 道馆占位与每日收益
    附件、徽章激活、回放存储及 0x358 事件放置条件。
  - 状态：schema v86 无联盟大赛/冠军赛季兑换表或列，`world.cpp`/
    `repository.cpp` 无 `0x5e89..0x5ea6` 处理，13 个 handler 全为 generated
    stub（`generated_handlers.cpp:7268-7488`，注册 18141-18153），
    vertical_slice/persistence_check 零命中。跨服 2 周排位+争霸战与跨角色
    8 道馆占位无法在单机单账号闭环，13 条保留 stub、不写空 handler。

- `PM_LastAlienWarDataManager` 至尊杯（异星战场决赛）7 条（`0x354f cs_alien_finals_records`、`0x3552 cs_alien_finals_list`、`0x3554 cs_alien_finals_guess`、`0x3556 cs_alien_finals_fight_replay`、`0x3558 cs_alien_finals_info`、`0x355a cs_alien_finals_stake_list`、`0x355c cs_alien_finals_self_info`，应答号为对应 +1 的 `0x3550/0x3553/0x3555/0x3557/0x3559/0x355b/0x355d`，切片 49 冻结）：
  - 入口：`xml/functions:81` type 207「异星战场」（50 级/VIP6）与
    `xml/courtmoudle:8` 入口，`xml/function_rule:11` 为 702 至尊杯规则、
    `:16` 为 207 规则；无 702 独立功能/入口节点。`PM_FunctionManager::init.c:
    292-294` 实例化 `PM_WorldKingInterface`（0xcf），其在 `+0x70` 创建
    `PM_LastAlienWarDataManager` 并注册全部 7 个应答；`PM_LastAlienWar` 构造
    另注册 `0x3550/0x3553/0x3557/0x3559/0x355b`，`PM_LayerLastAlienGuess`
    注册 `0x3555`，`PM_LayerWorldKingMain::init` 在 `addLastWarLayer` 失败时
    补注册 `0x3559`。`PM_LayerWorldKingMain::addLastWarLayer` 按
    `getCurrentStatus/getCurrentRound` 与 `PM_WorldKingInfo::getisOpen()==3`
    创建 `PM_LastAlienWar`；`PM_LastAlienWar::onGroupClicked/onRecordClicked/
    onGuessClicked` 分别发 list/records/stake_list，`onRecordClicked` 走
    `PM_LastAlienRecordDelegate::onRecrodRequest` 发 fight_replay。
  - 触发与线序：`sc_alien_finals_info` = `u8 currentStatus, u8 currentRound,
    u32 currentRoundEndTime`，status>0 时续发 self_info 并为旧 status+1..新
    status-1 及新轮次补发 list(type,0)；`sc_alien_finals_records` =
    `u8 type,u8 group,u16 count+count×p_alien_finals_round_record`
    （`u8 round, u16 count, count×p_alien_finals_record`；record = 两段
    `String`+各一 `u32`、`u8 isAtkWin,u64 replayUID`，round!=0 先插占位行，
    count==0 提示 40000063）；`sc_alien_finals_list` = `u8 type,u8 group,
    u16 count+count×PM_RaceFighter`（`u32 roleID,String name,u128 fightPower,
    u16 level,u8 isMale,u8 title,u32 head,u8 vip`，与华丽大赛共用 reader）；
    `sc_alien_finals_guess` = `u8 status`，status==0 续发 self_info；
    `sc_alien_finals_fight_replay` 无状态头，直接回
    `TK_NetStructFight::sc_fight_request`；`sc_alien_finals_stake_list` =
    `u16 count(cap 3)+count×u32`；`sc_alien_finals_self_info` =
    `u32 roleID,u8 rank(<4),u8 group(<9)`。`protocol.yaml` 在 owner 与
    `PM_WorldKingInterface` 两处重复登记且漏列表行体/循环/回放帧。
  - 配表缺口：`xml/worldekill` 仅 level=40/vip=6/Rule 与 20 档 Title；
    `reward` 702 `reward_type=1` 有 4 档排名奖励（1/2/3-4/5-8：21008 天神礼盒、
    20007 金币、32142 时光魂石碎片），207 `reward_type=2` 为战场三榜；
    `email_system` 1080..1088 仅小组第一/四强/亚军/冠军/普天同庆/押注正确
    (2 倍徽章)/押注错误(退半本金)/战无不胜/至尊天下文案，无附件映射；
    `PM_LastAlienWarDataManager::read` 直接返回 1，无决赛配表加载。缺 207
    三榜前 3 名到 8 组资格的映射/战区规则、小组赛与淘汰赛赛程/轮次时长/
    对阵表、押注三档数值与赔率限额、战报与回放存储、1080..1088 邮件物品
    数量映射；`xml/worldcup` 为无关足球表。
  - 状态与冻结结论：schema v86 无至尊杯/异星战场决赛表或角色列，`world.cpp`/
    `repository.cpp` 无 `0x354f..0x355d` 处理，`vertical_slice`/
    `persistence_check` 零命中；7 条全为 generated stub
    （`generated_handlers.cpp:6933-7012`，注册 18114-18120），依赖跨战区小组赛/
    淘汰赛/竞猜/回放与异星战场每周资格，单服单账号无法形成真实赛程或结算。
    7 条保留 stub 不写空 handler，移入延期；无代码/schema 改动，基线
    577/543/401-855 不变（仍 v86）。

- `PM_WorldPVP8RanksManager` 跨服竞技场 11 条（`0x4165 cs_dojangrank_world_info → 0x4166`、`0x4167 cs_dojangrank_world_rank → 0x4168`、`0x4169 cs_dojangrank_world_buy → 0x416a`、`0x416c cs_dojangrank_world_refresh_enemy → 0x416d`、`0x416e cs_dojangrank_world_select_ger_type → 0x416f`、`0x4170 cs_dojangrank_world_fight → 0x4171`、`0x4172 cs_dojangrank_world_replay_list → 0x4173`、`0x4174 cs_dojangrank_world_replay_detail → 0x4175`、`0x4177 cs_dojangrank_world_ger_view_other → 0x4178`、`0x4179 cs_dojangrank_world_self_rank → 0x417a`、`0x417b cs_dojangrank_world_top_replay_list → 0x417c`，切片 48 冻结）：
  - 入口：`xml/courtmoudle:12` type 817「跨服竞技场」`unlocklv=80`，
    `xml/function_rule:96` type 817，`xml/functions` 无 817 行；
    `PM_FunctionManager::init.c:340` 为 0x331 实例化
    `PM_WorldPVP8RanksInterface` / `PM_WorldPVP8RanksManager`；
    `PM_LayerCourtMain::OnWorldPVP8RanksClick` 查询 0x331，
    `PM_NodeEntranceIndexUnit` 的 `onDetailClicked`/`checkWarning`/`onResetWnd`
    分支 0x331，`TK_SceneLoading::initDataOnFrame` 预取 info；与 type 813
    道馆、type 815 领域大师赛、切片 17 `PM_MapHallsManager` 均不同。
  - 触发与线序：入口发 info 后同步读旧 openState（openState==0 时按客户端
    硬编码 2017+season1 弹 30001009/30001015）；`sc_dojangrank_world_info`
    8 段 = `u16 count+count×u32 fightTimes`、`u32 buyCost`、
    `u16 count+count×u32 alreadyBuyTimes`、`u16 count+count×u32 canBuyTimes`、
    `u32 openState`、`u32 nextOpenTime`、`u32 enterFlag`、`u32 season`；
    `sc_dojangrank_world_rank` = `u32 currentIndex + p_dr_world_rank self +
    u16 count + count×row`（row=`u32 roleID,u128 fightPower,u8 sex,u8 title,
    u32 head,u16 level,string name,u8 vip,u32 rank,u32 selectGerType,
    u32×3,u16 gerCount+count×dr_ger_info,u32×4`）；`sc_dojangrank_world_buy`
    = `u32 status`，status=1 才追加 `u32 index,buyCost,alreadyBuyTimes,
    canBuyTimes`；`sc_dojangrank_world_refresh_enemy` = `u16 count+count×row +
    u32 refreshCost + row self + u32 status`；`sc_dojangrank_world_select_ger_type`
    = `u32 ignored,u32 selectKey,u32 status(客户端忽略)`；
    `sc_dojangrank_world_fight` = `u8 flag`（1：row self+count×row+u16+
    `sc_fight_request`+`PM_RewardInfo`；2：弹 21200007+领域文案；3：弹
    21200006 并重发 refresh_enemy；5：弹 10000138）；
    `sc_dojangrank_world_replay_list`/`sc_dojangrank_world_top_replay_list` =
    `u16 count+count×p_dr_dojang_replay_info`（两个 row(0x58)+u64 replayUID+
    u32 timestamp+u32 rankType+u32 result；top 应答号为 0x417c）；
    `sc_dojangrank_world_replay_detail` = `u8 status`，status!=2 时
    `u16+sc_fight_request`；`sc_dojangrank_world_ger_view_other` = `row other+
    u16 count+count×dr_ger_info`（cap 8）；`sc_dojangrank_world_self_rank` =
    `u16 count+count×u32`。`protocol.yaml:8701-8800` 多处字段缺失/失真，
    以反编译线序为准。
  - 配表缺口：`xml/world_eight_pvpranks_reward` 有 8 rewardicon（领域徽章
    图标/机型 CCBI/20093..20100 限时钥匙/20085..20092 永久钥匙）、85
    accumulate（1..15000 每日累计奖金池）、200 rewardpool（1..200 万分占比
    175..20）与 85 reward（1..15000 月末排行价值，仅 value1 非 0）；
    `xml/function_rule:96` 仅中文规则（月末各区各领域前 20 自动报名、8 领域
    独立、奖金池、赛季末统计各区总奖金池发给本区领域大师赛前 100 名、冠军
    永久飞机/前 100 限时 7 日飞机），无机读赛程/月历 epoch/开放结算时刻/
    奖金池公式/邮件附件；`xml/item/item` 20085..20100 均为 Type 19 飞机钥匙
    `effect=""`、无解锁/租期映射；`email_system` tid 1155..1162 跨服排名
    奖励、1163..1170 本区奖励文案仅排名占位无附件；`role_vip_config` 无 817
    列，`commonconfig` 无赛程配置。
  - 状态与冻结结论：schema v86 无跨服竞技场/8 领域排名/次数/购买/奖金池/
    战报/赛季表或 role 列；现有 `pvp_rank` 等为普通竞技场，
    `dojang_clear/dojang_daily` 属 type 813 道馆，均不可挪用。11 条全为
    generated stub（`generated_handlers.cpp:12504-12663`，注册 18522-18532），
    vertical_slice/persistence_check 零命中；依赖跨玩家 8 领域排行/跨区发奖/
    战报回放/飞机钥匙，单服单账号只能返回空榜或伪造数据，11 条保留 stub
    不写空 handler，移入延期；无代码/schema 改动，基线 577/543/401-855
    不变（仍 v86）。

- `PM_PVP8RanksManager` 领域大师赛（道馆竞技）10 条（`0x413d cs_dojangrank_info → 0x413e`、`0x413f cs_dojangrank_rank → 0x4140`、`0x4141 cs_dojangrank_buy → 0x4142`、`0x4144 cs_dojangrank_save_pos → 0x4145`、`0x4146 cs_dojangrank_select_ger_type → 0x4147`、`0x4148 cs_dojangrank_fight → 0x4149`、`0x414a cs_dojangrank_replay_list → 0x414b`、`0x414c cs_dojangrank_replay_detail → 0x414d`、`0x414f cs_dojangrank_view_other → 0x4150`、`0x4151 cs_dojangrank_self_rank → 0x4152`，切片 47 冻结）：
  - 入口：`xml/courtmoudle:11` type 815「道馆竞技」`unlocklv=80`，
    `xml/function_rule:92` type 815「领域大师赛」，`PM_FunctionManager::init`
    为 0x32f 实例化 `PM_PVP8RanksInterface` / `PM_PVP8RanksManager`（`xml/functions`
    无 815 行）；与 type 813 道馆 `PM_DojangManager`、type 817 跨服竞技场
    `PM_WorldPVP8RanksManager`、切片 17 `PM_MapHallsManager` 均不同。
  - 触发与线序：入口发 info+replay_list，主面板 init 发 rank(1)、选领域发
    rank(1..8)、reward 发 self_rank、confirmBuy 发 buy(count)；node 挑战发
    fight(rankType,targetRoleID,targetRank)，点击角色发 view_other(roleID,
    rankType)，选宠确认发 select_ger_type(rankType,selectKey)，战报条目发
    replay_detail(u64)。`sc_dojangrank_info` = 4×u32（fightTimes/buyCost/
    alreadyBuyTimes/canBuyTimes）；`sc_dojangrank_rank` = `u32 rankType +
    p_dojangrank_rank self + u16 count + count×row`（cap 15），row=`u32
    roleID,u128 fightPower,u8 sex,u8 title,u32 head,u16 level,string name,
    u8 vip,u32 rank,u32 selectGerType`；`sc_dojangrank_buy` = `u32 status`，
    status=1 才追加 `u32 buyCost,u32 alreadyBuyTimes,u32 canBuyTimes`；
    `sc_dojangrank_select_ger_type` = `u32 ignored,u32 selectKey,u32 status`
    （status=1 更新 manager+0x20/+0x68 及本人行 +0x38）；`sc_dojangrank_fight`
    = `u8 flag`（1：self+count×row+u16+`sc_fight_request`+`PM_RewardInfo`；
    2：弹 21200007+领域文案；3：弹 21200006 并重发 rank）；`sc_dojangrank_
    replay_list` = `u16 count + count×{string atk,string def,u16 atkRank,
    u16 defRank,u64 replayUID,u32 timestamp,u32 rankType,u32 result(0/1/2)}`
    （cap 30，timestamp 降序）；`sc_dojangrank_replay_detail` = `u8 status`，
    status!=2 时 `u16 + sc_fight_request`；`sc_dojangrank_view_other` =
    `TK_DataTeamCompare::read(true)`；`sc_dojangrank_self_rank` = `u16 count +
    count×u32 rank`（cap 8）。`0x4144 save_pos` 客户端零调用且请求 2×u32/应答
    读 3×u32 不一致；`protocol.yaml` 对 fight/buy/replay/view_other/self_rank
    的字段多处缺失或折叠，以反编译线序为准。
  - 配表缺口：`xml/function_rule:92` 仅中文规则（8 领域各一榜、只能挑更高
    名次、精灵属性匹配领域、8 领域共享每日 10 次免费+VIP2 买 30 次、胜负均给
    属性徽章、每天 22:00 邮件结算、多领域多份奖励），无日重置/22:00 时区、
    购买价格/上限、挑战名次范围、胜败徽章数量机读表；`xml/dojang_rank_reward`
    有 8 条 `<index type=1..8>`（徽章图标+金币/钻石图标）与 148 条 `<reward>`
    覆盖 1..1000 名，但 value1..3 未绑定物品 id、无发奖触发/领取记录；8 个
    领域徽章物品两组（Type 19 `32058..32065` / Type 90 `32068..32075`）
    `effect=""` 无属性且无胜/负/排名对应数量；`email_system` tid 1154 为本地
    8 领域名次占位邮件，1155..1162 属 type 817；`email_content` 301..307 为
    战报文案；`role_vip_config` 无 815 列。`world_eight_pvpranks_reward` 属
    type 817（8 rewardicon/85 accumulate/201 rewardpool/86 reward），留给
    `PM_WorldPVP8RanksManager`。
  - 状态与冻结结论：schema v86 无领域大师赛/道馆竞技表或 role 列；现有
    `pvp_rank` 等为普通竞技场，`dojang_clear/dojang_daily` 属 type 813 道馆，
    均不可挪用。9 条有 UI 入口命令均依赖跨玩家 8 领域排行榜、共享次数与购买
    扣钻、挑战换位、战报回放存储、22:00 邮件结算及多领域名次；单服单账号只能
    返回空榜或伪造数据，10 条全为 generated stub（`generated_handlers.cpp:
    9027-9155`，注册 18263-18272），vertical_slice/persistence_check 零命中。
    10 条保留 generated stub 不写空 handler，移入延期；无代码/schema 改动，
    基线 577/543/401-855 不变（仍 v86）。

- `PM_ExtremeFightManager` 极限挑战 7 条（`0x57e5 cs_extremeFight_info → 0x57e8
  sc_extremeFight_info`、`0x57e9 cs_extremeFight_mirrorList → 0x57ea`、
  `0x57eb cs_extremeFight_chooseMirror → 0x57ec`、`0x57ed
  cs_extremeFight_buyCount → 0x57ee`、`0x57ef cs_extremeFight_fight → 0x57f0
  sc_fight_request`、`0x57f1 cs_extremeFight_rank → 0x57f3`、`0x57f5
  cs_extremeFight_refreshMirror → 0x57f6`，切片 19 冻结）：
  - 入口 `xml/functions`/`xml/courtmoudle` type 838、等级 95；`PM_LayerProvingMain::
    onFunctionClick` 0x346 调 `PM_ExtremeFightManager::cs_extremeFight_info`，
    `PM_LayerExtremeFightMain` 依赖 `TK_GroupData::getTeamType` 与双排布阵。
  - 已有表：`xml/exchapter` 50 关×12 怪物/品阶 + 5 奖励槽 + npc_speak；
    `xml/exchapterreward` `rankreward1` 11 档 + `rankreward2` 8 档；`initConfig`
    加载 `xml/exchapter.xb`（table 0x24）与 `exchapterreward.xb`。
  - 线序重点：`0x57e5→0x57e8`（+3）、`0x57f1→0x57f3`（+2）非连续；`0x57e8` 读
    `u32 currentStage, u16 buyCostGold, u8 challengeCount, u8 assistCount,
    u8 status(2=关闭), u32 nextRefresh, u16 selfGerCount+rows{u32 gerType,u16
    quality,u32 level}, u32 teammateRoleID, string teammateName, u32
    teammateHead, u128 teammatePower, u16 teammateLevel, u16
    teammateGerCount+同形行, u8 flag, u32 timestamp`；`0x57ea` 读 `u16 count +
    {u32 roleID,string name,u32 head,u128 power,u16 level,u16 gerCount+行,u8
    flag}`；`0x57ee` 仅 `u8 status`，0 时追加 `u8 newChallengeCount,u16
    nextCostGold`；`0x57f0` 0 时追加 `sc_fight_request` + `PM_RewardInfo`；
    `0x57f3` 读 `u8 rankType, 自己行, u16 count+行`（行 `u16 rank,u32
    roleID,string name,u32 head,u8 sex,u8 title,u16 level,u8 vip,u16,u32,u32`）；
    `0x57f6` 读 `u8 status,u32 timestamp`。`0x57ec` 被 Invite 回调当空体关闭。
  - 数值缺口：规则 838 仅中文（每周一 10:00 刷新、双人组队/镜像、每日挑战/
    助战次数、10 关/10 助战上榜、每 10 分钟排行、结算发奖等），无赛季 epoch、
    每日重置、初始/购买次数与价格上限、镜像刷新费用与池、助战奖励池/上限、
    排行积分与发奖/领取状态；handler 全 stub、Role 无组队/镜像/次数/进度/
    排行/领奖状态，无法在单账号形成真实闭环，按规则冻结。
- `PM_EndlessTowerManager` 无尽之塔 10 条（`0x5c31→0x5c32 time`、`0x5c33→
  0x5c35 worldProgress`、`0x5c36→0x5c38 rank`、`0x5c39→0x5c3a
  rankReward`、`0x5c3b→0x5c3d info`、`0x5c3e→0x5c3f towerPlayer`、`0x5c40→
  0x5c41 fight`、`0x5c42→0x5c43 buyFightCount`、`0x5c44→0x5c45 shop`、
  `0x5c46→0x5c47 shopBuy`，切片 19 冻结）：
  - 无 `xml/functions`/`courtmoudle` type 849；仅 `xml/function_rule` type 849
    中文规则（不定时全民闯塔活动、闯塔/展示两阶段、全服累计层数奖励、个人层数
    排行邮件奖励、每层勇气勋章、展示期商店、随机百分比增益/概率跳层、每日次数
    刷新/失败扣次/钻石买次数）。`PM_NodeActivityEntryAll` 在 `isOpen()` 时创建
    `PM_NodeEndlessTowerEntrance`，`isOpen`/`canBreak` 仅比较
    `sc_rushTower_time` 下发的时段 u32；`initConfig()` 直接 `return 1`，无任何
    XML 加载，全部内容由协议/服务器驱动。
  - 线序：`0x5c31→0x5c32` 3×u32；`0x5c33→0x5c35`（+2）`u32 + u16 count +
    rows{u32,u32,PM_RewardInfo}`；`0x5c36→0x5c38`（+2）排行；`0x5c39→
    0x5c3a` `u16 count + rows{u32,u32,PM_RewardInfo}`；`0x5c3b→0x5c3d`（+2）
    `u32 + u16 count+rows{u16,u32} + u32 + u16`；`0x5c3e→0x5c3f`(+1) 玩家层数
    行；`0x5c40→0x5c41`（客户端 `sc_rushTower_fight` 4 字节空函数）；
    `0x5c42→0x5c43` `u8 status`（0 追加 u16 newCount）；`0x5c44→0x5c45`
    `u16 count + PM_Anniversary4_ShopItem::Read`；`0x5c46→0x5c47`
    `u32 status,u32 itemID,u32 stock`。rank/towerPlayer/shopBuy 有客户端并发锁。
  - 缺口：无关卡/层数/怪物、掉落与累计奖励、商店条目/价格/限购、增益概率与
    数值、跳层概率、初始/购买次数与价格、活动/结算时间等任何表格；Role/
    repository 无塔层数、次数、勋章、库存、增益、排行或领奖状态；全服累计与
    排行属跨服展示；10 条全 stub，按规则冻结。
- 切片 19 无代码/schema 改动（仍 v84），基线 `vertical_slice` 572 /
  `persistence_check` 535 / `stub_report --no-log` 396/860 不变。

- `PM_LayerKingRaceInterface` 王者争霸（华丽大赛）余量 7 条（`0x3483
  cs_race2_sign → 0x3484`、`0x3487 cs_race2_arena_fighter → 0x3488`、
  `0x3489 cs_race2_fight → 0x348a sc_fight_request`、`0x348d
  cs_race2_get_gamble → 0x348e`、`0x348f cs_race2_do_gamble → 0x3490`、
  `0x3491 cs_race2_final_info → 0x3492`、`0x3498 cs_race2_cancel_sign → 0x3499`，
  切片 20 冻结）：
  - 入口 `PM_LayerKingRaceInterface::getFunctionType()=0xd0`（`xml/functions`/
    `courtmoudle` 208“华丽大赛”45 级），但 `createEntryDialog @0x1764778` 恒返回
    0，原 UI 无入口；M36 已完成 `0x3481/0x3485/0x348b/0x3496` 共 4 组协议级断言
    （空赛季/开关回显/20 行演示淘汰赛/空回放 ack）。
  - 线序/入口：`sign(u8)` 仅报名面板 `onCommitClick`（选 4 赛区之一后）发出；
    `sc_race2_sign` 只读 `u8 status`（1 重拉 info，2/3 提示）。`cancel_sign` 仅
    取消确认框发出；`sc_race2_cancel_sign` 只读 `u8 status`（1 重拉 info，2/3/4
    提示）。`sc_race2_info 0x3482` 尾 u32 实际读入 `+0xb0` 为取消报名价格
    （`getNowPriceForCancelSign`），不是 lastReplayID（后者在 `+0xb4` 仅由
    `cs_race2_get_fight_rec` 本地写入，空赛季两者为 0，不破坏 M36 断言）。
    `0x3487` 空请求→`sc_race2_arena_fighter` 读 `u16 count + count×
    arena_fighter{u32 roleID,string name,u8,u8,u32,u128,u8,u32,u32,u16,u32}`；
    `0x3489` 请求 `{u32 roleID,u8}`→`0x348a` 读 `u8 status`，status=1 时再读
    `u8 myDice,u8 enemyDice,u16 count`，count!=0 时读 `sc_fight_request`（客户端
    置 fight_type 0x15、写骰子并打开 `PM_KingRaceBattle::scene` 后重发 arena）；
    `0x348d`→`0x348e` 读 `u16 count + gamble_info{u32,u32,u32,u32,u8}` 再固定读
    8 组 `{u32,u32}`；`0x348f` 请求 `{u32,u32,u32}`→`0x3490` 仅 `u8 status`
    （1..7 全为提示）；`0x3491`→`0x3492` 读 `u16 count + arena_fighter` 行并把首个
    roleID 设 kingID（`+0xe8`）。
  - 配表缺口：`xml/race` 与 `xml/function_rule` 208 仅中文规则且互相矛盾
    （33 vs 45 级、6 vs 7 阶段、小组 3 轮 vs 6 轮；后者写押注上限
    100W/200W/400W/800W、押中 2 倍本金、7 档邮件发奖），无任何机读赛程 epoch、
    赛区/分组/种子、晋级榜 4 席对手、各区前 4 选手、骰子战结算、取消价格公式、
    竞猜赔率/注额/返还、邮件奖励物品数量或荣耀殿堂/称号数据；`king_box`/
    `king_buff` 属其他系统。
  - 状态缺口：Role/repository/catalog 无赛季阶段、报名/晋级榜、小组与淘汰对
    阵、竞猜下注、战报/骰子、荣耀殿堂或发奖状态；7 条均 generated stub，单账号
    只能返回空表或编造跨服淘汰赛数据；不写空 handler，保留 stub 并登记延期。
  - 切片 20 无代码/schema 改动（仍 v84），`vertical_slice` 572 /
    `persistence_check` 535 / `stub_report --no-log` 396/860 不变。

- `PM_DimensionSpaceManager` 次元空间 10 条（`0x5d5d cs_DimensionSpace_info →
  0x5d5e`、`0x5d5f cs_DimensionSpace_select → 0x5d60`、`0x5d61
  cs_DimensionSpace_maininfo → 0x5d62`、`0x5d63 cs_DimensionSpace_fight →
  0x5d64`、`0x5d65 cs_DimensionSpace_attr_cfg → 0x5d67`、`0x5d68
  cs_DimensionSpace_add_attr → 0x5d69`、`0x5d6a cs_DimensionSpace_reward →
  0x5d6c`、`0x5d6d cs_DimensionSpace_refresh_reward → 0x5d6e`、`0x5d6f
  cs_DimensionSpace_roll → 0x5d70`、`0x5d71 cs_DimensionSpace_rank → 0x5d73`，
  切片 22 冻结）：
  - 入口：`xml/functions` + `xml/courtmoudle` type 851“次元空间”20 级，
    `allowShow=1`、`getFunctionType()=0x353`，但
    `PM_DimensionSpaceInterface::createEntryDialog @0x135855c` 恒返回 0，原 UI
    入口被阻塞；`PM_RefreshManager::functionDimensionSpace` 与
    `TK_SceneLoading::initDataOnFrame` 仍可能发 `cs_DimensionSpace_info`。
  - 线序：客户端 10 组 sc 全部可读：`sc_info` 为
    `{u8 state,u32 start,u32 end,u8 selectStar,u8 firstEnter}`，`state==2` 且
    `[start,end]` 内含当前时间时立即回发 `cs_DimensionSpace_maininfo`；
    `sc_select` 仅 1 字节；`sc_mianinfo` 为
    `u16 dungeonID,u32 monsterID,u16 monsterQuality,u16 rewardDungeonID,
    PM_RewardInfo,u8 selectStar,u32 dimensionPower,u32 atkPercent,
    u32 hpPercent,u8 fightCount,u16 powerGainCount+count×u8,u16 lastDungeonID`；
    `sc_fight` 为 `u8 status`（1 提示 20000135），0 时再读
    `u8 flag,TK_NetStructFight::sc_fight_request`（用户端设 `fight_type=0x1b`）、
    `PM_RewardInfo,u16`；`sc_attr_cfg` 为 `u16 count + count×{u8,u8,u8}`；
    `sc_add_attr` 为 `u8 status`，0 时再读
    `u32 atkPercent,u32 hpPercent,u32 dimensionPower`；`sc_reward` 为
    `u8 rewardPos,u8 rewardDrawCount,u16 count+count×PM_DimensionSpaceReward
    {u8,PM_RewardInfo,u8,u8},u8 curProcess,u8 maxProcess`；`sc_refresh_reward`
    仅 `u8 status`；`sc_roll` 为 `u8 status`，0 时再读
    `PM_RewardInfo,u8 rewardPos,u8 rollNum`；`sc_rank` 为
    `u8 + u16 count+count×PM_DimensionSpaceRankRoleInfo{u8,u16,string,u32,
    u32,u8,u16,u16,PM_RewardInfo}`。
  - 配表缺口：无任何实际 XML 加载或 dimension/space 命名配表；仅
    `xml/function_rule` functionType=851 的中文规则写开放时段 10:00~22:00、
    4 难度（各含简单/普通/困难、当日不可改）、每日 3 次免费探索（失败扣 1，
    支援 60 能量）、层奖励 10/20/30 能量、能量强化自身、每胜 30 次一拨骰
    奖励（抽完才刷新、可耗材刷新）、历史 20 层以上可扫荡（上限 90 层）、
    骰子次数存上限 10。缺难度/关卡/怪物表、层奖励池与稀有度概率、能量强化
    的属性和 ATK/HP 系数/代价、扫荡结果、刷新材料与成本、排行奖励分区/赛季
    时间/重置时刻等可机读参数。
  - 状态缺口：Role/repository/catalog 无 state/start/end/selectStar/firstEnter、
    dungeonID/monsterID/monsterQuality/rewardDungeonID、探索/胜利计数、能量、
    强化、历史层数、奖励池/次数、扫荡、跨玩家排行数据；18 个调用点依赖这些
    服务端下发字段与排行，无法在不编造活动经济/怪物/排行数据的前提下实现真实
    闭环，10 条全部保留 generated stub。无代码/schema 改动（仍 v85），
    `vertical_slice` 575 / `persistence_check` 538 / `stub_report --no-log`
    401/855 不变。

- `PM_AdvBossMananger` 挑战 Boss 7 条（`0x3f49 cs_exboss_get_info → 0x3f4a`、
  `0x3f4e cs_exboss_hit → 0x3f4f`、`0x3f50 cs_exboss_buy_times → 0x3f51`、
  `0x3f52 cs_exboss_get_reward → 0x3f53`、`0x3f55 cs_exboss_refresh →
  0x3f56`、`0x3f57 cs_exboss_buy_cost → 0x3f58`、`0x3f59 cs_exboss_onekey →
  0x3f5a`，另推 `0x3f54 {u16 haveTimes}`，切片 23 冻结）：
  - 入口可达：`xml/functions` + `xml/courtmoudle` type 304“挑战”15 级
    （`0x130`、`obj_entrance_tap.ccbi`），由 `PM_AdventureEntry::onEntryClicked` /
    `createFunctionDialog`、`PM_LayerProvingMain::onFunctionClick`、
    `PM_RefreshManager::functionAdventure`、`PM_FunctionManager::taskFunctionJump`、
    `TK_SceneLoading::initDataOnFrame`、`PM_NodeEntranceIndexUnit::onResetWnd` 进入；
    协议/线序已从 7 个 `cs_*`、7 个 `sc_*` 与 `PM_ExBossDtl`/
    `PM_ExBossHarm`/`PM_ExBoss_TimesDtl` 恢复：`sc_exboss_get_info` 依次为
    `PM_ExBossDtl{u16 bossID,u16 bossLevel,u8 isGetReward,u64 bossMaxHp,u64 bossHp,
    PM_RewardInfo}` + `u16 hitCount + hitCount×(u16 hit,u64 harm)` +
    `PM_ExBoss_TimesDtl{u16 haveTimes,u16 canBuyTimes,u32 nextRefSec,u8 usedFreeRef}`
    + `u16 nowHit,u16 maxHit,u64 oneHit`；`sc_exboss_buy_cost` 线序为
    `{u16 buyTimesCost,u16 refreshCost,u16 timeRecoverySeconds,u16 freeRefreshCost}`
    （与 `protocol.yaml` 名称顺序不同）；`sc_hit` 仅 `u8 status`；
    `sc_buy_times` 为 `u8 status`（1 后接完整 TimesDtl）；`sc_get_reward` 为
    `u8 status,u16 rewardCount+rewardCount×PM_RewardInfo,u16 infoCount+
    infoCount×完整 get_info`；`sc_refresh` 为 `u8 status`（1 后接 `u16 count+
    count×完整 get_info`）；`sc_onekey` 的 `0x3f5a` 客户端未注册/未处理。
  - 规则可读但无本地配表：`function_rule` 304 说明免费 30 次/日、每 10 分钟
    恢复 1 次、每日 24 点重置次数与 Boss（满血 1 级）、击杀后开箱领奖并刷下一
    级/最高级循环下一只、VIP 可买次数、VIP9 一键挑战、手动刷新重置等级与血量
    且每日首次免费、奖励为键石碎片/Mega 石碎片/精灵碎片；但
    `PM_AdvBossMananger` ctor 无 `initTemplete`/XML 加载、layer 无 XML 读取、全
    `decoded_xb/xml` 无 exboss/advboss 配表。缺失 Boss 轮换池/ID/等级上限、HP
    与重置曲线、hit/harm/oneHit 片段及暴击/连击生成规则、Boss→碎片物品/数量
    映射（仅 16001..16024 通用钥石碎片与 `ger_handbook_source` 文本，无精灵映射）、
    VIP 买次数上限/价格/恢复/免费刷新表（`vip_content` 只有 3..6 次及 VIP9 一键
    挑战描述，`21000112` 本地化 JSON 不在 decoded_xb）与一键挑战结算规则。
  - 状态缺口：Role/repository/catalog 无 bossID/bossLevel/isGetReward/hp/maxHp/
    reward、hit 列表/nowHit/maxHit/oneHit、haveTimes/canBuyTimes/nextRefSec/
    usedFreeRef、免费刷新/购买成本/恢复秒、每日 24 点重置与领奖状态；7 条均为
    服务端下发数据，无法在不编造 Boss/伤害/碎片奖励/VIP 经济的前提下形成真实
    扣费/发奖闭环。7 条全部保留 generated stub，不写空 handler；无代码/schema
    改动（仍 v85），`vertical_slice` 575 / `persistence_check` 538 /
    `stub_report --no-log` 401/855 不变。
- `PM_CampaignManager` 冒险/战役 14 条（`0x3fad/0x3faf/0x3fb1/0x3fb3/0x3fb6/
  0x3fb8/0x3fba/0x3fbc/0x3fbe/0x3fc1/0x3fc4/0x3fc6/0x400e/0x400f`，另推
  `0x3fb5`，切片 24 冻结）：
  - 入口 type 303“冒险”1 级可达，`onLoadingScene` 发 info/offline，
    chapter_info 由 manager 内部追发；但普通战斗/扫荡/快速/章节领奖/查看章节/
    背包满等 8 条 `cs_*` 在 readable 无外部调用点，`PM_LayerCampaign` 战斗
    相关方法（onFastClick/toFight/toGetReward/bettack/resetMap/initTask/
    onMapClick 等）为 4 字节空实现；`start_reward`、`package_full/ok` 的应答
    不在 manager 分发中。
  - 已恢复线序：sc_info `{u16 chapterID,u32 buyQuickCount,u32 quickFightSec,
    u8 buyQuickToday,u32 coin,u32 exp,u16 raidTimes}`；sc_challenge
    `{u8 status[,u16 rewardCount,PM_RewardInfo×n,u16 dungeonID]}`；sc_raid
    `{u8 status[,u16 count,count×{u8 result,u16 rewardCount+PM_RewardInfo×n,
    u16 dungeonID}]}`；sc_offline_reward `{u32 offlineSec,u16 rewardCount+
    PM_RewardInfo×n,u16 triCount}`；sc_tri `{u16 eventID,u16 rewardCount+
    PM_RewardInfo×n}`；sc_use_elixir `{u8 status}`；sc_buy_quick `{u8 status[,
    u32,u32 triCountLow16,u16 rewardCount+PM_RewardInfo×n]}`；
    sc_get_pass_reward `{u8 status[,u16 rewardCount+PM_RewardInfo×n,
    u16 nextChapterID]}`；sc_chapter_info `{u8 status,u16 gerCount,
    gerCount×{u16 dungeonID,u8 passTimes},u32 coin,u32 exp}`；
    sc_set_reward_chapter `{u8 status}`；sc_challenge_boss `{u8 status}`；
    sc_rank `PM_CampaignRankData self + u16 count + count×PM_CampaignRankData +
    u32 firstSkinID`（单行 14 字段 `{u32 rank,string name,u32,u8,u8,u128,u32,
    u16,u8,u8,u16,u8,u8,u16}`）。
  - 配表缺口：`campaign_area` 5 区 346 章、`campaign_chapter` 347 章
    （10000 新手 + 10001..10346）347 task/3934 ger/1812 reward、
    `campaign_event` 16 条；`initTemp` 解析器支持 bossid/bossrank/bossreward/
    coin/exp 但 XML 0 条出现，无 Boss/章节 coin exp 数据；无普通关卡强度/
    等级/技能与单 ger 奖励来源；挂机 coin/exp 速率、离线上限、triCount 上限
    与事件间隔/权重、quick 价格/每日上限（客户端硬编码 300s 冷却与
    min(buyQuickCount,120)*60+10800 展示时长）、elixir 服务端时长/收益
    （仅 20080..20084 Desc 文本含分钟数）、raid 次数/成本、rank 赛季/榜单/
    首名皮肤奖励全部缺失。
  - 状态缺口：Role/repository/catalog 无 chapter/progress、pass 状态、
    buyQuick 计数/冷却、offlineSec/triCount/raidTimes/coin/exp、boss 与 rank
    状态；关键写命令无客户端调用点，不编造挂机经济与跨玩家排行，14 条全部
    保留 generated stub；无代码/schema 改动（仍 v85），575/538/401-855
    不变。
- `Proto_campDefense` 保卫营地 9 条（`0x6271/0x6278/0x627a/0x627c/0x6280/
  0x6282/0x6285/0x6287/0x628a`，切片 25 冻结）：
  - 无 `functions`/`courtmoudle` 入口，`function_rule` 879 仅规则文本；
    真实入口为 `PM_LayerFriendshipCompetition::onCampDefenseClick`，而
    FriendshipCompetition 面板需 `0x58b0 sc_friendshipCompetition_info`
    的活动时间窗 `[+0x4c,+0x50]`、队伍/成员和 `PM_FriendshipCampManager`
    营地币；本服务端 FriendshipCompetition(43 条)/FriendshipCamp(36 条)
    均无真实实现（全 generated stub），`0x58b0` 不会返回，入口不可达。
  - 线序已恢复：`0x6277` = `{u8 state,u32,u32 stageEndTime,u32,u16 stamina,
    u32 heartPos,u32×3 heartCondition,u64 defense, fighters{u64 gerUID,
    u16 type,u16×3,u32×2,u8 slot,u8 dead, effects{u16 kind,u16 n,n×u32}},
    monsters{u16 id,u16 skin,u16 slot,u64 hp,u64 maxHp,u32},
    buffs{u32 id,u16,u16 n,n×u32}, u32 triggerReadyTime}`；`0x6279/0x627b`
    `{u8 status,u64 uid}`；`0x627d {u8 status,u64,u8,u64,u8}`；`0x627e/
    0x627f {u8 flag[,u16 count+rows]}`（0 增量/非 0 全量替换双消费者）；
    `0x6281 {u8 flag[,u16 count+buff rows]}`；`0x6282` 请求 u16 bossSlot、
    `0x6283 {u8 status,u16,u64}`；`0x6286 u16 count+{u8 type,string,
    u16,u16 skillId,u64 value,u32 time}`；`0x6289 u16 count+{u16 slot,
    u16 skillId,u64,u32 castTime,u16 n,n×u8 targetSlot}`；`0x628b` 请求
    u16 count、应答 `{u8 status[,u16 stamina]}`。
  - 配表只有 6 张：`campdefense_buff/classadd/classcounter/effect/
    monster/skill`（10 Boss+2 分身仅 class/name/spine/skin/desc，技能仅
    文本/特效；commonconfig 仅 4/3/8/3/2/100/100/1 与特效路径）。缺
    入侵时间表/阶段时钟、Boss HP/攻防/等级/分身与变身阈值（规则文本中的
    %/分钟不可机读）、技能伤害/概率/CD、每 20% 血撤退后的重置规则、击杀/
    失败奖励（email tid 1227/1228 仅占位符）、营地币扣费/上限/经济来源、
    队长权限与跨成员共享 Boss 状态。
  - Role/repository/catalog 无任何保卫营地状态，且核心循环为同一营地多人
    共享 Boss、队长布阵与成员派遣，无法在不编造 Boss/奖励/共享状态的前提
    下实现单人闭环；9 条全部保留 generated stub，无代码/schema 改动
    （仍 v85），575/538/401-855 不变。

- `Proto_maze` 究极之洞（迷宫）10 条（`0x61a9/0x61ab/0x61ad/0x61b1/0x61b3/
  0x61b9/0x61bb/0x61bd/0x61c1/0x61c4`，应答 `0x61aa/0x61ac/0x61ae/0x61b2/
  0x61b4/0x61ba/0x61bc/0x61be/0x61c2/0x61c5`，push `0x61b5/0x61b6/0x61b7/
  0x61b8/0x61bf/0x61c0/0x61c3`，切片 26 冻结）：
  - 入口为本地 `xml/guandu_map` keyPoint `moveId=100000 究极之洞
    buildingType=870`（路网 真新镇→常磐市→尼比市→岔路口1→究极之洞）；
    `PM_LayerZoomBigMap::actionStop_callFunc` 点击 0x366 设 autoJump 并发
    `cs_maze_info(1)`，`taskFunctionJump(0x366)` 同样直发；ZoomMap 由
    `taskFunctionJump(0x356)` 的 `0x27a3/0x27a4`（当前 stub 回 u32 0）打开。
    `xml/functions`/`xml/courtmoudle` 的 type 819 实际挂
    `PM_MMOCampaignInterface`（0x333，createEntryDialog 返回 0），不是 maze；
    `function_rule` 870 仅中文规则（每日 1 次/1 张 36001 挑战券、随机 2–5
    层、末层 Boss、放弃关闭、生存无限周榜）。
  - 线序：`0x61aa {u32×4}`；`0x61ac {u32 mode,u32 status,u32 floorID,u32,
    u32 mapID,u16 entityCount, entity×{u32 uid,u32 cell,u32 typeID,u16
    eventCount,event×{u32 eventID,u32 eventType,u16 paramCount,
    paramCount×u32}},u32,u32,u32}`；`0x61ae {u32,u32}`；`0x61b2 {u32×4}`；
    `0x61b4 {u32×4}`（result 10..995 查本地化 80450016+result）；
    `0x61b5 {u32 mode,u32,u32,PM_RewardInfo}`；`0x61b6 {u32 mode,
    PM_RewardInfo}`；`0x61b7 {u32 mode,u16 count,row×{u32 goodsID,
    PM_RewardInfo,u32 cost,u32 buyLimit,u32 alreadyBuy,u8 discount}}`；
    `0x61b8 {u32 mode,u16 n,n×u32 entityUID}`；`0x61ba {u32 mode,u32 result,
    u16 fightCount,fightCount×PM_FightInfo,PM_RewardInfo}`；`0x61bc
    {u32 status}`；`0x61be {u32 action,u16 n,n×ItemData}`（0 清/1 加/2 删/3
    替换）；`0x61bf {u32 mode,PM_MazeDialogInfo{u32,u32,string,u16 n,row×
    {u32,u32,string,u16 n2,n2×u32}}}`；`0x61c0 {u32,u32,u32,string}`；
    `0x61c2 {u32 mode,u16 n,row×{u32 rank,u32,u32,string name,u32×5}}`；
    `0x61c3 {u32 mode,u32,u32}`（生存 +0x88/+0x8c 任一 <1 结束）；
    `0x61c5 {u32 mode,u16 n,row×{u16 start,u16 end,PM_RewardInfo}}`；
    请求均先写 mode：`0x61b1/0x61b9/0x61bb` 依次为 mode+实体 UID+参数，
    `0x61b3` 另带 `u16 paramCount + u32×n`（对话选项 id）。
  - 配表仅 `xml/maze` 6 张：`maze_mapInfo` 210 张（15×25、themeId 1..7）、
    `maze_theme` 7 行 CCB 天气路径、`maze_resource` 136 行资源路径、
    `maze_eventdes` 20 行纯文案模板、`maze_landform`/`maze_landform_survival`
    各 210×375 packed `object*1000+terrain` 静态蓝图（末有垃圾行/字节）。
    缺层数生成/mapID 选取、怪物与 Boss 属性技能、宝箱与通关奖励、商店货架/
    价格/限购/折扣、对话/公告内容、生存体力计步/计分、每周排行赛季与奖励表
    （`p_maze_rank`/`p_maze_reward` 只是线序 DTO，email tid 1222 仅邮件文案）；
    Role/repository/catalog 无任何迷宫状态。10 条保留 generated stub，无代码/
    schema 改动（仍 v85），575/538/401-855 不变。

- `PM_TwinsManager` 双子副本 14 条（`0x3c29/0x3c2b/0x3c2d/0x3c38/0x3c3a/
  0x3c3c/0x3c3e/0x3c40/0x3c45/0x3c49/0x3c4e/0x3c4f/0x3c51/0x3c56`，应答
  `0x3c2a/0x3c2c/0x3c2e/0x3c39/0x3c3b/0x3c3d/0x3c3f/0x3c41/0x3c46/0x3c4a/
  0x3c53/0x3c50/0x3c52/0x3c57`，推送 `0x3c2f/0x3c44/0x3c54`，切片 27 冻结）：
  - 入口 `xml/functions:121`/restrict 与 `xml/courtmoudle:66` 均为 type 709
    「双子」level 60（activateccbi `gui_guide_twins`，sprite
    `obj_entrance_twins.ccbi`）；`function_rule` 709 规则为 10 人跨服副本，
    1 人单排/2~5 人组队、每日 1 次免费 + 1 次钻石购买跨天清零、2 阶段 4+2
    首领、同专精 100% 异专精 50% 伤害、75%/50%/25% 血量免疫与换位、40 分钟、
    5 档伤害排名宝箱。客户端 `PM_FlyMain::onTwinsClick`、
    `PM_LayerUnionPlaneSign::onTwinsClick`、`taskFunctionJump(0x2c5)` 先查
    60 级门槛再依次发 `info` 与（未进准备态）`war_base_info`；`guandu_map`
    的 `moveId=320000 双子岛` 只是海路标签。
  - 线序（客户端读取）：请求 `sign/mov/attack/open_reward_box` 带 `u8`，
    `role_dtl` 带 `u32 roleID,u32 serverID`，`talk` 为裸字符串无 u16 长度
    （与 generated `ReadString` 冲突），其余空请求；`0x3c2a info
    {u16×5,u16 count+u32×n,u8,u8,u16 boxCount+box(u8 id,u8 status,u8 level),
    u16 rankCount+PM_Twins_Rank_Del×n(u32 roleID,u32 serverID,u16 level,
    string name,u64 score,u8 type),u8,u32}`；`0x3c2c sign {u8,u32,u32,u32}`；
    `0x3c2e buy {u8,u16,u16}`；`0x3c3b war_base_info {u8,u8,u32,u16 posX×10,
    u16 posY×10,u16 homeCount+PM_Twins_Home×n,u16 mineCount+PM_Twins_Mine×n,
    u16 playerCount+PM_Twins_Player×n}`（Home/Mine/Player 及矿点血量/属性/
    坐标/移动全部由服务端下发）；`0x3c3d self {PM_Twins_Player_S,u16}`；
    `0x3c3f mov {u8}`；`0x3c41 attack {u8,sc_fight,奖励列表}`；
    `0x3c44 update {u16 playerStateCount+PM_Twins_Player_S×n,
    u16 mineStateCount+PM_Twins_Mine_s×n}`；`0x3c46 role_dtl
    {u16 fairyCount+PM_Carlos_Fairy×n,u16,战报尾}`；`0x3c50 get_talk
    {u16 count+PM_Twins_Talk(u32 roleID,string name,string data)}`；
    `0x3c52 rank {u16 count+PM_Twins_Rank_Del}`；`0x3c57 open_reward_box
    {u8 status[,u16 rewardCount+TK_RewardData×n]}`；`0x3c54` 无包体结束战场。
    `0x3c4a` 已注册但 manager 无 case，`0x3c53` 为聊天广播。
  - 配表缺口：`PM_TwinsManager` 构造函数三个配置钩子
    `initAirCraftTemplete`/`initDragonIslandTempLete`/`initDragonBoxTemplete`
    反编译均为 8 字节 `return 1` 空函数；无 `xml/twins*`/`*dragon*` 目录，
    “双子”只出现在 `functions`/`courtmoudle`/`function_rule`/`email_system`
    （邮件 tid 1118–1120）与 `guandu_map` 标签。规则中的 10 人匹配、首领阶段
    与血量阈值、专精倍率、40 分钟时钟、伤害排名宝箱、每日次数/钻石价格、
    矿点血量产出、飞机属性与聊天/挂机处罚均无机读表；线序中的 `0x3c53`
    裸字符串与 `0x3c57` 奖励尾包也无官方字段表。
  - Role/repository/catalog 无任何双子战场/次数/宝箱/排行/聊天状态；核心循环
    是 10 人跨服岛屿场景 + 4+2 首领 + 飞机/矿点 + 排名宝箱，服务端必须完整
    生成并同步所有玩家状态，无法在不编造全部数值与跨服状态的前提下实现；
    14 条全部保留 generated stub，无代码/schema 改动（仍 v85），
    575/538/401-855 不变。

- `PM_FarmerBattleManager` 农场大作战（阵营战）14 条（`0x4a39/0x4a3b/0x4a3d/
  0x4a3f/0x4a41/0x4a43/0x4a45/0x4a47/0x4a49/0x4a4c/0x4a4f/0x4a51/0x4a55/
  0x4a57`，应答 `0x4a3a/0x4a3c/0x4a3e/0x4a40/0x4a42/0x4a44/0x4a46/0x4a48/
  0x4a4b/0x4a4e/0x4a50/0x4a52/0x4a56/0x4a59`，推送 `0x4a54/0x4a5a`，
  切片 28 冻结）：
  - 入口不在 `xml/functions`/`courtmoudle`：一条来自大冒险邀请
    `PM_LayerAdventureV2BeInvited`（活动窗口内 `energy+info`），另一条来自
    主界面小游戏 `PM_LayerPopMiniGameUnit` case 2 → `PM_FarmerBattleEntrance`
    （等级 ≥120、`0x62ee` 小游戏列表、活动窗口内），两条入口在现有服务端
    都因 `0x62ee` 空列表与 `0x4a3a` 全 0 窗口打不开。
  - 配表仅有 `xml/farmbattle/farmbattle_resource` 7 行（7 主题 UI）、
    `farmbattle_charge` 3 行（6/30/50 元档）和 `farmbattle_buff` 87 行
    （7 主题×3 区×3 付费档+免费档，主题 22 多一组免费 buff 1013，付费档给
    20/105/180 体力与 5/20/30 分钟 1 倍收益），`initConfig`/`initBuffConfig`
    只加载后两张表。
  - 规则 `function_rule` 885 与 `email_system` tid 1235–1280 只描述双阵营
    3 区（缴费/制热/供暖）操作、2 分钟回 1 体力、末 3 天翻倍、能量前区流后区、
    供暖总量定胜负、贡献榜邮件与充值选区倍率/系统定时 buff，缺少体力上限/
    初始值/单次消耗、每区产出/递增、排行与战报结构、8 组领奖内容、活动
    时间表与结算发奖/称号、充值到账与系统 buff 时间表等全部机读数值。
  - 服务端 `0x62ee` generated stub 回空列表、`0x29ec cs_shop_set_pay_type`
    只打日志不回 `0x29ed`、`0x4a3a` 回全 0 窗口，`0x4a49→0x4a4b`/
    `0x4a4c→0x4a4e`/`0x4a57→0x4a59` 三组非连续应答与 `0x4a54/0x4a5a`
    推送都未在 `frame.hpp` 登记；双阵营共享的 3 区计数、太阳、玩家数、
    贡献榜、战报、领奖、充值到账与 Role 状态均不存在。14 条全部保留
    generated stub，无代码/schema 改动（仍 v85），575/538/401-855 不变。

- `PM_CrossFogManager` 迷雾探索 14 条（`0x62d4/0x62d6/0x62d8/0x62da/0x62dd/0x62e0/
  0x62e3/0x62e6/0x62e8/0x62ea/0x62ec/0x62ee/0x62f2/0x62f5`，应答 `0x62d5/0x62d7/
  0x62d9/0x62db/0x62de/0x62e1/0x62e4/0x62e7/0x62e9/0x62eb/0x62ed/0x62ef/0x62f3/
  0x62f6`，推送 `0x62f1/0x62df`，切片 29 冻结）：
  - 入口为主界面小游戏 `0x62ee` 列表 gameType=1 → `PM_CrossFogEntrance`
    （`TK_SceneLoading` 启动即发 `is_open/mini_game_show`，`PM_LayerPopMiniGameUnit`
    case 1 创建入口，`onClick` 发 `is_open+info`，`PM_CrossFogEntrance::onServerMsgRecv`
    校验等级 >80 或 VIP >3 后打开菜单）；关闭菜单 `goFunction(0x12d=301)` 是返回
    `xml/functions` type 301「主页」，不是活动入口。
  - 线序：`is_open` 回 `u8 stage`；`info` 回 `u32 endTime,u8 sceneId,u64 maxScore,
    u16 rankNum,u8 tickets,u8 canBoughtNum,u16 costNum`；`buy_ticket` 回
    `u8 status,u16 rankNum`；`achieve_list` 回 `u16 count` + 行
    `u8,u8,u8,u32,PM_RewardInfo` + `u16,u64×4`；`achieve_reward` 应答先 `u8 status`
    再匹配键+`u8,u8,u8,u32,PM_RewardInfo`（协议 dump 漏结构体）；`rank_list` 回
    `u16 + 行(string,u32,u32,u8,u16,u16)`；`start` 回 `u8 status` + 两层嵌套落物表
    `u16 outerCount, per-row u16 innerCount + inner×u16`；`next`（请求 u32 score）
    回同形落物表 + `u8 gameLv`；`upload` 请求 `u8,u16`、应答 `0x62e7` 被忽略；
    `finish` 回 `u8 status + PM_RewardInfo + u32 serverResultIntegral`，主界面
    handler 无条件本地结算；`preview_reward` 回 `u16 + u16 itemID 列表`；
    `mini_game_show` 回 `u16 + 行(u8 gameType,u32 begin,u32 end)`；`rank_preview`
    回 `u16 + 行(u16 rankStart,u16 rankEnd,PM_RewardInfo)`；`use_item` 回 `0x62f6`
    仅触发刷新技能消耗。所有应答均与请求连续 +1。
  - 配表仅有 `xml/crossfog` 4 张带 BOM/3 行表头/末行垃圾字节的 TSV：
    `fog_exploration` 50 关（`time=30,speed=3,scene_speed 0.5→0.1`）、
    `fog_exploration_main` 5 关（ccbi、图标路径、`Invincible_time=8,
    Invincible_point=100, integral5..10=10/10/15/20/25/30`）、
    `fog_achievement_reward` 32 档（积分 200..3000 七档 + 次数 3..50 九档 × scene 1/2，
    每档 4 个道具）、`fog_rank_reward` 7 档（1..200 名，每档 4 个道具）；`initConfig`
    只读表 `0xa7/0xa8/0xa9/0xaa`。规则 884 只给中文流程（训练场无限金币/探索每日 1
    免费票+钻石买票/多关提速/8 秒无敌/3 障碍/3 奖励类/结束后 10 分钟展示发排行奖励
    +7 档称号/等级 >80 或 VIP >3）；道具 21641–21646 为技能耗材，规则写极光炮清
    20/40 与翡翠之心描述清 50 冲突；缺活动时钟、每日/购买次数价格上限、落物生成表、
    障碍/掉落表、积分随机区间与双倍规则参数、技能冷却/消耗校验、成就进度去重、
    全服排行与称号发奖状态。
  - 核心玩法是客户端本地实时飞行与逐行落物生成，服务端需下发两层落物表并校验碰撞
    上传/最终分数；目前 `generated_handlers.cpp` 14 条全部 generated stub：
    `is_open/buy_ticket/finish/upload/use_item` 不写应答，其余只写固定 0 占位
    （`mini_game_show` 空列表、`is_open` 无 stage、`info` 全 0，`achieve_reward`/
    `start` 等长度与客户端读取不一致），且 Catalog/Role/repository 无 crossfog
    状态。14 条保留 generated stub，无代码/schema 改动（仍 v85），
    575/538/401-855 不变。

- `PM_EatKingManager` 干饭王 10 条（`0x4b01 cs_foodie_time → 0x4b02`、
  `0x4b03 cs_foodie_info → 0x4b04`、`0x4b05 cs_foodie_start → 0x4b06`、
  `0x4b07 cs_foodie_eat → 0x4b08`、`0x4b09 cs_foodie_end → 0x4b0a`、
  `0x4b0b cs_foodie_task → 0x4b0d`、`0x4b0e cs_foodie_commit_task → 0x4b0f`、
  `0x4b10 cs_foodie_buy_count → 0x4b11`、`0x4b12 cs_foodie_rank → 0x4b14`、
  `0x4b15 cs_foodie_reward → 0x4b17`，无推送；切片 30 冻结）：
  - 入口为主界面小游戏浮窗 `PM_LayerPopMiniGameUnit::onResetWnd` case 3 →
    `PM_EatKingEntrance`（列表来自 `0x62ee cs_planeExplore_mini_game_show` 的
    gameType=3），`onClick` 要求等级 ≥120（`0x78`）且 `serverTime` 在
    `0x4b02 {u32 begin,u32 end,u8 gameID}` 窗口内，随后发 `0x4b0b task` 与
    `0x4b03 info`，收到 `0x4b04` 才打开 `PM_LayerEatKingMain`；
    `TK_SceneLoading::initDataOnFrame` 启动即注册并发 `0x4b01 time`；
    `xml/functions`/`courtmoudle` 无该玩法入口。
  - 线序（无推送，`0x4b0b→0x4b0d`、`0x4b12→0x4b14`、`0x4b15→0x4b17` 三组
    非连续，`frame.hpp` 未登记、generated 仍按 `request+1` 回包）：
    `time` 回 `u32,u32,u8`；`info` 回 `u32 gameEnd,u32 score,u16 leftTimes,
    u32 countCost,u32 maxScore,u8 roleState,u32 roleStateEndTime`；
    `start` 回 `u8 status[,u32 gameEndTime]`；`eat` 回 `u8 status[,u16 delta,
    u8 multiplier,u32 currentScore,u8 roleState,u32 roleStateEndTime]`；
    `end` 回 `u8 status[,u32 score,u32 result]`（result 0 失败/非 0 胜利）；
    `task` 回 `u16 count + count×{u16 taskID,u32 progress,u8 state}`（0/1/2）；
    `commit_task` 请求 `u16 taskID`、成功 `{u8 1,u16 taskID,u16 leftTimes}`
    （protocol.yaml 把分支读 3 次 u16 误列，实际只读一次 leftTimes）；
    `buy_count` 回 `u8 status[,u32 countCost,u16 leftTimes]`；
    `rank` 回 `u16 count + count×{u16 rank,string name,u32 serverID,
    u32 headID,u8 sex,u8 title,u16 level,u32 score} + self{同 8 字段}`；
    `reward` 回 `u16 count + count×{u16 id,u16 flag,PM_RewardInfo}`
    （protocol.yaml 漏掉奖励结构体）。
  - 客户端状态机：`PM_LayerEatKingMain` 用 `0x4b04 gameEndTime` 判定本局是否
    进行中（过期且非 0 自动发 `cs_foodie_end`），`onStartClick` 发 start 成功后
    本地清零分数并 `leftTimes-1`，移动与食物刷新在本地、吃到食物即发
    `cs_foodie_eat` 并消费服务端分差/加倍/总分/中毒状态，倒计时归零或手动
    结束发 `cs_foodie_end` 后显示结果页；中毒状态由 `info/eat` 回包的
    `roleState/roleStateEndTime` 驱动（`efc_foodie_zhongdu.ccbi` 与反向操作）；
    购买次数按钮只看服务端下发的 `countCost`；任务/排行/领奖页分别在
    init 时拉 `task/rank/reward`。
  - 本地配表仅 3 张（TSV 3 行表头、非 BOM、末行带尾垃圾字节）：
    `foodie_resource` 3 行（ID 31/32/33，仅地图/UI/建筑/食物/角色 spine 与
    `be_hit_delay` 150/150/224 展示资源）、`foodie_task` 6 行（ID 1001/1011/
    1021/1031/1041/1051，仅 `ID/des/rewardnum`，分别充值一次 +2 次、消耗
    20000 钻石与排位赛/3V3/修行之地/跨服竞技场各 +1 次；客户端还读不存在的
    `maxValue` 列恒 0）、`foodie_language` 74 行（ID 1..74 人物/建筑/AI 气泡
    文案与 showCD 7s、disappearCD 2..3s）。规则 `xml/function_rule` 886 只有
    中文说明：VIP 每日免费次数仅列 VIP1=3/VIP2=4/VIP5=5/VIP10=6/VIP15=8
    （缺 VIP0 与中间档）、每日购买上限 5 次、任务可得次数；每局 5 分钟，食物
    随机加分或扣分（扣分不加倍）、可能中毒反向操作；单局总分上限 500（超过
    失败），胜利有效分进排行、失败 0 分；排行 ≥60000 才可按排名领奖，活动
    结束邮件发奖。`xml/email_system` tid 1241 只有「最强干饭王排名奖励」邮件
    文案占位，无奖励内容；`xml/item`/`role_vip_config` 无本玩法奖励/称号/
    购买消耗配置。
  - 缺口/冻结结论：`generated_handlers.cpp` 10 条全为 generated stub
    （`17868–17877` 注册）：`time` 回 `{0,0,0}`、`info` 7 字段全 0、`start`
    回 status=0、`eat/end/task/buy_count/reward` 固定 0 占位、`commit_task`
    回 status=0、`rank` 回空列表加全 0 自己行；`0x62ee` 空列表导致入口不显示，
    `0x4b02` 全 0 导致入口校验失败。缺活动时钟与主题 gameID、完整 VIP 免费
    次数、购买货币/价格公式、食物正负分随机区间/加倍概率/中毒概率与时长、
    单局/历史最高分与角色状态持久化、任务进度来源（充值/消费钻石/排位/3V3/
    修行之地/跨服竞技场）与领取去重、全服排行/60000 门槛/赛季结算/排行奖励/
    称号/邮件发奖；Catalog/Role/repository 无任何 foodie 状态。属于全服排行
    与多系统任务进度玩法，且关键数值与奖励表缺失，10 条保留 generated stub，
    无代码/schema 改动（仍 v85），575/538/401-855 不变。

- `PM_FishingMatchManager` 钓鱼大赛 5 条（`0x5655 cs_fishingCompetition_info →
  0x5656`、`0x5657 cs_fishingCompetition_rod_open → 0x5658`、
  `0x5659 cs_fishingCompetition_rod_close → 0x565a`、
  `0x565b cs_fishingCompetition_rank → 0x565d`、
  `0x565f cs_fishingCompetition_reward → 0x5661`，另推送
  `0x565e sc_fishingCompetition_finishTarget`；切片 31 冻结）：
  - 入口为 `xml/functions` type 828「钓鱼大赛」level=90/vip=1 与
    `xml/courtmoudle` court type 828 unlocklv=90；
    `TK_SceneLoading::initDataOnFrame` 启动即发 `0x5655`，
    `PM_LayerCourtMain::onFunctionClick`、`PM_LayerProvingMain::onFunctionClick`、
    `PM_FunctionManager::taskFunctionJump` 的 `0x33c` 分支也发 `0x5655`；
    `PM_FunctionManager::onServerMsgRecv` 收到 `0x5656` 后按 `matchState`
    （!=2 发 `0x565b` 拉排行，==2 开 `PM_LayerFishingMatchMain`）分派，
    `PM_LayerFishingMatchMain` 在 `matchState==3` 弹提示并 `goFunction(0x2d4)`
    退出。
  - 线序（`0x565b→0x565d`、`0x565f→0x5661` 两组非连续，
    `frame.hpp` 未登记、generated 按 `request+1` 会回 `0x565c/0x5660`；
    `0x565e` 穿插其间为推送）：
    `info` 回 `{u8 state,u32 timestampStart,u32 timestampBite,
    u32 timestampTimeout,u8 rodLevel,u8 rodSkinId,u32 targetId,
    u8 targetNum,u8 targetTotalNum,u8 matchState,u32 matchTimestamp,
    u16 rank}`，客户端用 `timestampStart + fishing.xml` 鱼竿 `time1` 本地算
    `timestampEnd`；`rod_open` 回 `{u8 status[,u32 timestampStart,
    u32 timestampBite,u32 timestampTimeout]}`，status=0 成功；
    `rod_close` 请求 `{u32 timestamp}`（0 时填 serverTime）回
    `{u8 status[,u32 itemID,u16 count,u8 targetNum]}`，status=0 成功并存入
    `tmpFishDataArray` 供起竿动画，失败立刻重发 `info`；
    `rank` 回 `self{u16 rank,u32 uid,string name,u32 headID,u8 vip,
    u8 vipFlag,u16 level,u8 sex,u8 targetNum,u16 elapsed,u32 serverID} +
    u16 count + count×{同 11 字段}`（protocol.yaml 漏循环语义，`elapsed`
    为完成用时秒数）；`reward` 回 `{u16 count,count×{u16 id,u16 flag,
    PM_RewardInfo}}`（protocol.yaml 漏 `PM_RewardInfo`，`id` 匹配
    `fishingmatch.xml` 的 `startRank`）；推送 `0x565e` 为 `{u16 rank}`，
    置 `missionCompleted` 并关闭任务页。
  - 客户端状态机：`PM_LayerFishingMatchMain` 按 `state` 切空闲/垂钓按钮，
    点击开始发 `rod_open` 后 `triggerAction(0xb)` 抛竿；`countdownTick` 按
    `serverTime` 比较 `bite/timeout/end` 切 spine 动作(0xc/0xe)并在结束发
    `info`；手动收竿发 `rod_close(serverTime)`，成功后按末项 Type 92 鱼播
    `fish_%d` 动画并刷新 `targetNum/missionCompleted`，完成后可继续钓；
    任务/图鉴/排行/奖励页分别读 `target/targetTotal/rank/elapsed` 与配置档位，
    排行页领奖按钮发 `0x565f`。
  - 本地配表：`xml/fishingmatch` 27 行（末行截断 `</reward>` 且带尾垃圾字节）
    仅 8 条 preview（33060..33067，全部 `istarget="0"`）与 11 档排名展示区间
    （1..999999，只有 `startRank/endRank/Rankicon/strings`，无奖励道具/数量）；
    `xml/fishing` 221 行（尾垃圾字节）含 10 级钓鱼等级、8 根鱼竿 lv0..7
    （`maxlevel="6"` 与 lv7 并存，`time1` 25..120 秒/`time2` 360..1200 秒）、
    30 档鱼篓、3 个渔场（各 24 条 preview 与目标标记），全是静态配置；
    `xml/item/item` 的 33060..33067 为 Type=92「钓鱼大赛中的特殊鱼类」，
    `xml/develop` 67 条 `<fish>` 喂食属性，33101/33102 为 Type=19 鱼竿物品；
    `xml/function_rule` 828 仅中文说明：周末 10:00-12:00 开启、开赛派发目标
    鱼种与数量、按完成目标用时排名、只有完成者可上榜领奖、鱼竿等级生效、
    鱼直接获得且完成后可继续钓、结束后统计排名并邮件发奖；822/521 为普通
    钓鱼与果实喂食说明；`xml/email_system` tid 1183/1184 只有个人/参与奖文案，
    无奖励附件与领取状态。
  - 缺口/冻结结论：`generated_handlers.cpp` 5 条全为 generated stub
    （`4576–4662` 注册 `17934–17938`）：`info` 12 字段全 0、`rod_open`
    回 status=0 加三段 0 时刻、`rod_close` 回 status=0 加 0 物品/0 数量/
    0 进度、`rank` 回全 0 自己行加空榜、`reward` 回 3 个 u16 0；同链普通
    钓鱼 `PM_FishManager` 9 条（`4443–4575` 注册 `17925–17933`）也全是
    只回 0/空占位的 generated stub，Catalog/Role/repository 无钓鱼鱼竿、鱼篓、
    渔获或比赛状态，导致比赛 `rodLevel`、产出目标鱼与进度均无来源。缺周末
    场次与目标鱼/数量排期、咬钩概率与鱼种权重、服务端对 `time1/time2` 的
    校验、全服完成用时排行、11 档排名奖励道具与数量、邮件发奖与领取去重、
    跨局/赛季持久化；属于全服计时排行 + 活动赛季结算 + 邮件发奖玩法且关键
    奖励/目标配表缺失，5 条保留 generated stub，无代码/schema 改动（仍 v85），
    575/538/401-855 不变。

- `PM_FriendshipCompetitionManager` 友谊比拼 21 条（`0x58ad info→0x58b0`、
  `0x58b1 create→0x58b2`、`0x58b5 all_team→0x58b7`、`0x58b8 search→0x58b9`、
  `0x58ba join→0x58bb`、`0x58bc invite→0x58bd`、`0x58be answer→0x58bf`、
  `0x58c1 commit_task→0x58c2`、`0x58c4 reward→0x58c6`、
  `0x58c7 bountyTask_info→0x58c9`、`0x58ca bountyTask_commit→0x58cb`、
  `0x58cc boss_red→0x58cd`、`0x58ce boss_info→0x58d0`、
  `0x58d1 boss_open→0x58d2`、`0x58d3 boss_active→0x58d4`、
  `0x58d5 boss_fight→0x58d6`、`0x58d7 boss_box→0x58d8`、
  `0x58d9 boss_give→0x58da`、`0x58db boss_view_other→0x58dc`、
  `0x58dd kick_info→0x58de`、`0x58df kick→0x58e0`；另推送
  `0x58b4 sc_msg`、`0x58c0 sc_notice` 与客户端 `0x58c3`；切片 32 冻结）：
  - 入口为 `xml/activity` 第 19 行 `activity_id=18`「友谊比拼」（`node_id=1`）；
    `PM_NodeActivityEntryAll::onResetWnd` 取类型 `0x12` 创建
    `PM_NodeFriendshipCompetitionEntrance`，`PM_LayerHome::onResetWnd` 按
    `getPM_ActivityCfgByID(0x12)` 创建同一入口，`TK_SceneLoading::initDataOnFrame`
    启动即发 `0x58ad info`；入口 `onClick` 发 `0x58c7 bountyTask_info`、
    `0x58cc boss_red`、`0x58ad info` 并注册 `0x58b0`，可见性由
    `PM_FriendshipCompetitionManager::isOpen()` 用 `info` 的 `startTime/endTime`
    与 `serverTime` 判定。当前 `0x58b0` stub 全 0/结构错位使窗口为 0，入口隐藏。
  - 线序（`info→+3`、`all_team/reward/bountyTask_info/boss_info→+2` 共 5 组
    非连续，`frame.hpp` 未登记，generated 按 `request+1` 回错 5 个 cmd）：
    `info` 回 `{u32 teamId,u32 leaderUid,u16 memberCount,memberCount×
    {u32 uid,string name,u32 headID,u8 sex,u32 serverID,u32 dailyPoints,
    u32 totalPoints,u128 fightPower,u16 level,u32 skinID,u8 成员状态,u8 序号,
    u8 营地等级,u16 营地帐篷ID,u8 尾标记},u32 personalDaily,u32 personalTotal,
    u32 teamTotal,u16 taskCount,taskCount×{u16 taskId,u32 progress,
    u8 committed},u32 startTime,u32 endTime,u32 campCoin,u8×4}`（`campCoin`
    写入 `PM_FriendshipCampManager::setCampCoin`）；`create/commit_task` 成功回
    `u8 0` 重拉 `info`；`reward` 按 `tab=1..4` 回
    `{u8 tab,u16 count,count×{u32 id,u32 state,PM_RewardInfo}}`；
    `all_team` 回 `{u8 type,u16 count,count×{u32 teamId,u32 field1,string name,
    u32 teamPoints,u8 memberCount}}`，`search` 回 `{u16 count,count×同队伍行}`；
    `join/invite/answer/kick` 以 `u8 status`（answer 另回 `u16 msgId`，kick 另回
    `u32 uid`），`kick_info` 回 `{u32 uid[,u8,u32,u8,u8,u8]}` 写入成员 0x58..0x66；
    `bountyTask_info` 回 `{u32 personalValue,u32 teamValue,u16 personalCount,
    count×{u16 id,u32 threshold,PM_RewardInfo,u8 state},u16 teamCount,count×同上,
    u32 limitStart,u32 limitEnd}`；`bountyTask_commit` 请求 `{u8 group(1/2),
    u16 taskId}` 回 `{u8 status[,u8 group,u16 taskId,PM_RewardInfo]}`；
    `boss_red` 回 `u8 redDot`；`boss_info` 回 `{u8 status,u16 rate,
    u32 monsterTypeID,u16 monsterRank,u64 curHp,u64 maxHp,u8 boxStatus,
    u8 leftFightCount,u16 activeCount,activeCount×{u32 uid,u8 active},
    PM_RewardInfo reward,u32 consumeRepeatFlag,u16 personalRate,u16 maxRate}`；
    `boss_open` 回 `u8 status`（0 置 status=2）；`boss_active` 回
    `{u8 status[,u32 uid,u8 active,u16 rate,u8 boxStatus]}`；`boss_fight` 回
    `{u8 status[,sc_fight_request,PM_RewardInfo]}`；`boss_box` 回
    `{u8 status[,PM_RewardInfo]}`；`boss_give` 请求 `u32 uid` 回
    `{u8 status[,u8 leftFightCount]}`；`boss_view_other` 请求 `u32 uid` 回
    `{TK_DataTeamCompare,u32,u8}`（`PM_LayerFriendShipBossMain::displayCompare`
    消费并打开 `PM_LayerSecretPlacePlayerInfo`）。
  - 推送：`0x58b4 msg` 为 `{u16 count,count×{u16 id,u8 type,string text,
    u32 time}}`（置未读），`0x58c0 notice` 为 `{u8 type,u8 param}`
    （`type==1` 提示并重发 `info`），主界面另监听未建模 `0x58c3` 并
    `taskFunctionJump(0x12d)`。
  - 客户端状态机：主界面按 `teamId` 分无团/有团视图，读成员、任务、个人/团队
    友谊值与倒计时；建团（Head `confirmCreate`）、任务提交（Task
    `onCommitClick`）、搜索/加入（Search `all_team/search/join`）、好友邀请
    （Friend `invite`）、消息确认/忽略（Msg `answer`）、成员退出/踢人
    （Kick `kick_info/kick`）、四页签奖励（Reward `reward`）、两列里程碑
    （Limit `bountyTask_info/commit`，倒计时结束自动再拉）、Boss 面板
    （`boss_open/active/fight/box/give/view_other`）与营地入口
    （相邻 `PM_FriendshipCampManager` 17 条同样全为 stub）均由服务端状态驱动。
  - 本地配表：`xml/friendship_competition` 仅 7 行任务（表头 3 行、尾坏字节，
    task 1001..1061 / type 100..106：每日登录、修行之地、大冒险、钓鱼、
    时空要塞副本、充值、捕捉精灵，只有文案/次数与 1–5 友谊值，无任务奖励、
    每日阈值、队伍人数、6h CD、赛季时长/结算表）；`xml/secretplace_boss`
    10 行 boss 1..10 只有名称/图标/资源/描述，无 HP/技能/掉落/次数/奖励；
    `xml/function_rule` 840（9 条规则：不定期开放、成团才开任务、每日 0 点
    重置可刷新、达标记邮件奖励、好友/世界邀请、离队/被踢 6h CD 并扣团队
    友谊值、个人/团队友谊值决定赛季奖励档位、最后一天不可踢人）与 865
    （时空秘境：全队共享伤害进度、每人轮回印记激活阵眼 +30% 上限 300%、
    队长开法阵、每人每日 2 次可赠队友、活动结束重置且未领宝箱消失、Boss
    免控且第 11 回合秒杀）只有中文说明；`xml/email_system` tid
    1193/1194/1195/1219/1220 仅每日/个人/团队/个人营地/团队营地奖励邮件
    文案；`xml/medal/medal_handbook_list` 6 行与 `xml/item/item` 43004/43008
    仅称号展示，21211 为营地币；`xml/camp/*` 7 张表属相邻营地静态配置。
  - 缺口/冻结结论：`generated_handlers.cpp` 21 条全为 generated stub
    （`4965–5253`，注册 `17963–17983`）：`info` 写 31 个标量 0，`create/
    commit_task/kick/boss_view_other` 不写应答体，`boss_box/boss_fight` 只回
    status=0 缺 `PM_RewardInfo`/战斗结构，`boss_info` 写 14 标量与客户端
    8 字段+激活名单+`PM_RewardInfo`+3 尾字段不符，其余回全 0/空表伪成功；
    `protocol.yaml` 漏 `PM_RewardInfo`、两列悬赏循环、队伍/成员/任务循环与
    `create/commit/kick` 状态，`frame.hpp` 未登记 5 组非连续应答，2 条推送与
    `0x58c3` 未建模；Catalog/Role/repository/world.cpp 无友谊比拼状态。缺活动
    时钟、10 人团与匹配/邀请/CD、每日任务奖励与多系统进度、两列里程碑奖励、
    Boss 数值/贡献/阵眼/次数赠送/宝箱、营地币经济、4 页签奖励档位、邮件附件
    与发奖去重及赛季持久化，且相邻营地 17 条、保卫营地 9 条也全是 stub，
    无法形成单玩家闭环；21 条保留 generated stub，无代码/schema 改动
    （仍 v85），575/538/401-855 不变。

- `PM_GodSpBreakUpManager` 神兽突破/放生 7 条（`0x48b7 breakInfo→0x48b8`、
  `0x48b9 break→0x48ba`、`0x48bb breakRankTop→0x48bc`、
  `0x48bd breakRank→0x48be`、`0x48bf rewardPreview→0x48c1`、
  `0x48c2 reward→0x48c3`、`0x48c4 dailyRewardPreview→0x48c6`；切片 33 冻结）：
  - 入口：`TK_SceneLoading::initDataOnFrame` 创建并注册 `PM_GodSpBreakUpManager`；
    主城 CCB 选择器 `PM_LayerHome::onBreakUpRankListClick` 发
    `breakRankTop(0)`，`PM_LayerHome` 监听 `0x48bc` 后创建
    `PM_LayerBreakUpRank` 并替换主场景子层；`PM_LayerFormationGerEquip::
    onBreakUpClick` 发 `breakInfo(gerUID)` 并置 `+0x611=1`，收到 `0x48b8` 后
    创建 `PM_LayerGodSpBreakUp`；排行页签来自
    `xml/alpha_ger_equip/alphager_breakMenuConfig` 10 行（`gerTypeID` 0、
    38010..38090），奖励页签与每日奖励页签分别发 `rewardPreview` 与
    `dailyRewardPreview`，`PM_BreakUpRankReward::onGetClick` 发
    `breakRank_reward(gerTypeID,startRank)`。
  - 线序（`ResponseCommandFor` 缺 `0x48bf→0x48c1` +2、`0x48c4→0x48c6`
    +2 两组非连续映射，其余 5 组为 request+1）：
    `breakInfo` 请求 `u64 gerUID`，回 `{u64 gerUID,u16 breakLevel,
    u16 attrCount,attrCount×{u16 serverAttr,u64 value},
    u32 consumeItemTypeID,u16 consumeItemNum,u8 consumeGerNum,
    u32 breakSkillID}`；`break` 请求 `{u64 gerUID,u16 materialCount,
    count×u64 materialUID}`，回 `{u8 status}`；`breakRankTop` 请求
    `u16 gerTypeID`，回 `{u16 selectGerTypeID,u16 count,count×rankRow}`；
    `breakRank` 请求 `u16 gerTypeID`，回 `{u16 selectGerTypeID,
    u16 myCount,myCount×rankRow,u16 rankCount,rankCount×rankRow}`；
    `rankRow={u16 rank,u16 gerTypeID,u16 value,string playerName,
    u32 serverID}`，客户端按 `rank` 排序；`rewardPreview` 请求
    `u16 gerTypeID`，回 `{u16 selectGerTypeID,u16 count,count×{u16 startRank,
    PM_RewardInfo,u8 taskStatus}}`；`reward` 请求 `{u16 gerTypeID,
    u16 startRank}`，回 `{u8 status[,u16 gerTypeID,u16 startRank,
    PM_RewardInfo]}`；`dailyRewardPreview` 请求 `u16 gerTypeID`，回
    `{u16 selectGerTypeID,u16 count,count×{u32 startRank,u32 endRank,
    PM_RewardInfo}}`。`PM_RewardInfo` 为 5×u32（coin/roleExp/gerExp/gold/
    reputation）+ 道具行数组 + 精灵行数组，`protocol.yaml` 漏掉所有嵌套循环、
    `break` 材料数组与 `reward` 成功层 `PM_RewardInfo`；无推送。
  - 客户端状态机：`PM_LayerGodSpBreakUp` 用 `breakInfo` 填突破等级（写入
    `GerData+0x186`）、属性/差值、消耗道具/精灵数量与技能 ID；
    `findConsumeGerArray` 过滤同类型且 `star>7`、`breakLevel==0`、非目标自身、
    不在队伍、非经验卡/家园、`level<601` 且非 `isInMirror`，按品质等级排序；
    `onBreakUpClick` 校验选材数与道具库存后由 `FUN_016b2ae8` 发 `break`；
    `PM_LayerBreakUpRank` 用 Top/My/Rank 三个数组渲染，`PM_NodeBreakTopGer`
    与 `PM_NodeBreakRankInfo` 显示名次/精灵/数值/玩家名/区服，奖励行按
    `taskStatus` 渲染 `PM_RewardInfo`，成功领奖后把对应 `startRank` 行置 2 并
    弹 `TK_MessageTitleWithDetail` 奖励详情。
  - 本地配表：仅 `xml/alpha_ger_equip/alphager_breakMenuConfig` 10 行页签图、
    `xml/alphager_breakskill` 1 行（id=1/skillID=1001 神威，仅图标与中文描述）、
    `xml/email_system` tid 1225/1226 主榜/分榜奖励文案；`xml/item/item`
    20004..20008 只是奖励弹窗展示的宠物经验/训练师经验/徽章/金币/钻石图标。
    没有机读表定义突破等级上限、属性成长、消耗道具/数量、同类型材料数、
    技能解锁、主分榜排名奖励档位、每日奖励区间/PM_RewardInfo、活动/每日/
    赛季时钟或领奖去重。
  - 缺口/冻结结论：`generated_handlers.cpp` 5772–5869 全为 generated stub
    （注册 18021–18027）：`breakInfo` 写 9 个标量 0、`break` 回 status=0、
    `breakRankTop/breakRank` 空表、三个 reward 接口全 0/无奖励；
    `Catalog`/`Role`/`repository`/`world.cpp` 无突破/排行/领奖状态，schema
    v85 的 `ger` 无 `break_level`/突破属性列且 `WriteGerAlphaData` 硬编码 0。
    排行榜按精灵类型跨玩家、领奖需全服名次与发奖去重，且突破数值配表全部缺失，
    单玩家无闭环；7 条保留 generated stub，无代码/schema 改动（仍 v85），
    575/538/401-855 不变。

- `PM_GoldenMinerManager` 技巧大师赛（黄金矿工）14 条（请求 `0x4b65 time→0x4b66`、
  `0x4b67 info→0x4b68`、`0x4b69 exchange→0x4b6a`、`0x4b6b startmatch→0x4b6c`、
  `0x4b6f cancelmatch→0x4b70`、`0x4b72 gameinfo→0x4b73`、
  `0x4b75 catch→0x4b76`、`0x4b78 task→0x4b7a`、`0x4b7b commit_task→0x4b7c`、
  `0x4b7d rank→0x4b7f`、`0x4b80 reward→0x4b82`、`0x4b83 gaming→0x4b85`、
  `0x4b86 pay_reward→0x4b87`、`0x4b88 quit` 无应答体；另推送 `0x4b6d matchsuccess`、
  `0x4b74 gamescore`、`0x4b77 gameend` 与充值回调 `0x29ed`；切片 34 冻结）：
  - 入口：`TK_SceneLoading::initDataOnFrame` 创建 `PM_GoldenMinerManager`（加载
    `xml/technic_match/technic_match` 0xb0 / `technic_match_game` 0xb1 /
    `technic_match_recharge` 0xb2）、`registerMsg` 并启动即发 `time/gaming`；
    主界面小游戏列表 `0x62ee cs_planeExplore_mini_game_show` 的 gameType=4 行经
    `PM_LayerPopMiniGameUnit::onResetWnd/onClickGoFunc` 创建
    `PM_LayerGoldenMinerEntrance`，点击
    `PM_FunctionManager::taskFunctionJump(0x37a)` 校验 `isShowTime()`（
    `startTime<=serverTime<=showEndTime`）与 `level>=100 || vip>=3` 后发
    `info`+`pay_reward`，`0x4b68` 到达时创建 `PM_LayerGoldenMinerMain`。
    当前 `0x62ee` stub 空列表且 `time` 全 0，入口不可见/直跳被拦。
  - 线序（`0x4b78→0x4b7a`、`0x4b7d→0x4b7f`、`0x4b80→0x4b82`、`0x4b83→0x4b85`
    四组 +2 非连续应答与 `0x4b88 quit` 同号应答未在 `frame.hpp` 登记，另有 3 条
    推送与 `0x29ed` 未建模）：`time` 回 `{u32 startTime,u32 endTime,
    u32 showEndTime,u8 gameId}`；`info` 回 `{u32 todayBestScore,u8 rate,
    u16 count}`；`exchange` 请求 `{u8 type,u8 count}` 回 `{u8 status[,u16 count]}`；
    `startmatch/cancelmatch` 回 `{u8 status}`；`gaming` 回
    `{u16 count,count×{u16 cmdType,u8 state}}`；推送 `matchsuccess` 回
    `{u32 todayBestScore,u8 rate,PM_GoldenMinerOther}`，`Other` 为
    `{u32 todayBestScore,u8 rate,string name,u32 head,u8 isMale,u8 title,
    u16 level,u16 specialId,u32 trainerID,u32 equipSkin}`；`gameinfo` 回
    `{u32 gameEndTime,string name,u16 rowCount,rowCount×{u8 line,u16 boxCount,
    boxCount×{u32 boxId,u16 boxTypeId}},u32 otherEndScore}`；`catch` 请求
    `{u8 line,u32 boxId}` 回 `{u8,u8,u32 boxId,u16 effectType,u16 addScore,
    u32 buffValue}`（effectType 1/8 加分、3 特殊、4/5 钩速、6/7 道具流速）；
    推送 `gamescore` 为 `{u32 otherScore}`；`task` 回 `{u16 count,
    count×{u16 taskId,u8 taskType,u16 taskArg,u32 curValue,u32 maxValue,
    u8 state,PM_RewardInfo reward}}`；`commit_task` 请求 `{u16 taskId}` 回
    `{u8 status[,u16,PM_RewardInfo]}`；`rank` 回 `{u16 count,count×rankRow
    [,rankRow self]}`，`rankRow={u16 rank,string playerName,u32 serverId,
    u32 head,u8 isMale,u8 title,u16 level,u32 value}`；`reward` 回
    `{u16 count,count×{u16 start,u16 end,PM_RewardInfo}}`；`pay_reward` 回
    `{u16 count,count×{u16 price×10,u16 skip,PM_RewardInfo}}`；推送 `gameend`
    为 `{u8 result,u32 gameScore,PM_RewardInfo reward}`（result 0/1/2 负/胜/平）；
    `0x29ed` 为 `{u32 status,u32 param}`，由 `cs_shop_set_pay_type 0x29ec`
    触发、充值面板 status=1 时调 SDK `setSpPay`（无到账/发奖路径）。
  - 客户端状态机：Main 用 `info` 今日最高分/倍率/次数与 `time` 活动/展示时钟渲染；
    `startmatch`→匹配态，成功推送后 2 秒 `FUN_016c84a0` 发 `gameinfo` 创建
    `PM_LayerGoldenMinerGame`；对局中按 `gameEndTime` 倒计时、按行/列/箱型布置
    箱子、整块 Android 对手用 `robot_time_min/max` 与 `point/probability` 本地
    模拟分数，`updateItems` 命中箱子发 `catch`，`updateEffect` 处理 5 种 20 秒
    buff 与结束切 state=2；Reward 页用 `rank/reward` 按 `start-end` 渲染
    `PM_RewardInfo`；Achievement 页按 4 类 task 渲染并在 state=1 时发
    `commit_task`；Exchange 页读 21659/21660 与 `exchange=1`/`exchange_chip=40`
    发 `exchange`；Recharge 页按 7 行档位显示并监听 `0x29ed`；GameEnd 确认
    （`param_2==0x20`）发 `info`/清对手/关闭，Game 关闭确认发
    `quit`+`info`/清对手/关闭并投 `GoldenMinerRestart`。
  - 本地配表：`xml/technic_match/technic_match` 1 行 34 列（`time=120`、
    `player_speed=350`、`item_speed1..4=50/60/70/80`、`angle=30`、`speed=40`、
    `min=96`、`max=300`、`double=10`、`speed_up/down=5000` 与 20 秒、
    `flow_up/down=3000` 与 20 秒、`boom=192`、`garbage_point=1`、
    `robot_time_min/max=2/5`、`point="0,1,10,15,20,25,30,50"`、
    `probability="500,1500,2000,3000,1800,600,400,200"`、`exchange=1`、
    `exchange_chip=40`、`itemId1..6=1001,1002,1003,1021,1011,1031`），仅单局
    物理/概率/兑换消耗参数；`technic_match_game` 4 行（id 41..44 仅 main/scene/
    itemId1..6/rod 的 ccbi 路径）；`technic_match_recharge` 7 行（id 1..7，
    payid 21110..21116、recharge 6/30/50/100/200/500/1000、赠钻
    60/300/500/1000/2000/5000/10000、赠券 2/10/18/40/98/258/588 与档位图）；
    `xml/function_rule` 890 只有中文规则（120 秒、积分胜负、胜/平计每日最高分、
    每日仅 1 次最高分累加全服排行、每日 1 次免费、21659/21660 兑换次数、每局发
    入场券碎片、结束清次数保留券/碎片、3 积分道具+1 特殊+1 残渣+1 炸弹、5 种
    20 秒 buff、参与次数里程碑奖励、结束 1 天展示期）；`xml/functions` 无 890
    入口行；`xml/item/item` 21659 入场券 / 21660 入场券碎片均 Type=19，
    `item/itemsource` 只有通用 Type=305；`xml/email_system` tid 1244/1245/1266
    仅排行结算/对局结算/充值奖励文案。全库无成就任务表、局后结算奖励表、排行
    档位奖励表、充值奖励表及活动时钟/次数/匹配/邮件发奖状态。
  - 缺口/冻结结论：`generated_handlers.cpp` 5870–6022 共 14 条全为 generated
    stub（注册 18028–18041）：`time` 回 `{0,0,0,0}`、`info` 回全 0、`exchange`/
    `startmatch`/`cancelmatch`/`commit_task` 回 status=0、`gaming` 回 `{0,0,0}`、
    `gameinfo` 回 0/空串/0 行、`catch` 回 6 个 0、`task/rank/reward/pay_reward`
    回空列表、`quit` 无体；无 `0x4b6d/0x4b74/0x4b77` 推送与 `0x29ed` 回调；
    Catalog/Role/repository/world.cpp 无技巧大师赛状态，schema v85 无活动/
    次数/排行/任务/奖励表。玩法是跨玩家匹配实时对战 + 全服每日最高分排行 +
    多类奖励发放，缺全部奖励与状态表且单玩家无闭环，14 条保留 generated stub，
    无代码/schema 改动（仍 v85），575/538/401-855 不变。

- `PM_PracticelandManager` 修行之地 8 条（请求 `0x56b9 info→0x56ba`、
  `0x56bd buy→0x56be`、`0x56bf challenge_level→0x56c0`、
  `0x56c2 mapinfo→0x56c3`、`0x56c4 step_buy→0x56c5`、
  `0x56c6 move→0x56c7`、`0x56c8 fight→0x56c9`、`0x56ca exit→0x56cb`，另推送
  `0x56bc sc_role_update_practice_score`；切片 35 冻结）：
  - 入口：`xml/functions:129` type=829（0x33d，55 级、VIP1）激活 ccbi
    `gui_guide_trainplace`，`xml/courtmoudle:24` 主城入口
    `obj_entrance_trainplace.ccbi` unlocklv=55，`xml/function_rule:120` 10 条中文
    规则；`PM_FunctionManager::init` 注册 `PM_PracticelandInterface` 于 0x33d，
    `allowShow()=1`、`createEntryDialog()=0`，`onEntryClicked` 注册 `0x56ba`
    并发 `info`，`TK_SceneLoading::initDataOnFrame` 启动即建 manager 并发
    `cs_practiceland_info`。`createFunctionDialog` 按 `challengeState` 分流
    0→`PM_LayerPracticelandMain` / 非 0→`PM_LayerPracticelandMap`，
    `PM_PracticelandInterface::onServerMsgRecv` 收 0x56ba 后 `challengeState!=0`
    才注册 0x56c3 并补发 mapinfo，否则替换主场景子层。当前 `info` stub 全 0 →
    `challengeState=0`、`fightTimes=0`、`currentLevel=0`，主界面无可挑战关卡且
    `challenge_level` stub 恒 status=0 不回写 `fightTimes`，真实 UI 无法进图。
  - 线序（8 组均为 request+1，`frame.hpp::ResponseCommandFor` 无需新增映射；
    `protocol.yaml` 6746–6814 仅顶层裸字段，漏嵌套循环/`PM_RewardView`/
    `PM_RewardInfo`/条件尾随 `sc_fight_request`/推送）：`info` 回
    `{u32 gameState,u32 fightTimes,u32 alreadyBuyTimes,u32 canBuyTimes,
    u32 currentLevel,u32 challengeState}`；`buy` 请求 `u32` 回
    `{u32 status[,u32 fightTimes,u32 alreadyBuyTimes,u32 canBuyTimes]}`；
    `challenge_level` 请求 `u32 level` 回 `{u32 status[,u32 fightTimes]}`
    （status=1 置 `challengeState=level`，status=2 文案 21000152）；
    `mapinfo` 回 `PM_PracticelandMap::Read` = `{u32 score,u32 scoreMulti,
    u32 currentSlot,u32 step,u32 alreadyBuyStep,u32 canBuyStep,u16 rewardCount,
    count×PM_RewardView,u16 slotCount,count×PM_PracticelandSlot}`；
    `PM_RewardView` = `{u8 kind,u32 value}`（kind 1..5 固定 20007/20008/20006/
    20005/20004 币种，6 道具/7 精灵时 `value=(typeID<<16)|count`）；
    `PM_PracticelandSlot` = `{u32 id,u32 state,u32 eventType,u16 monsterCount,
    count×u32 monsterTypeID,u16 rewardCount,count×PM_RewardView}`（state 0/1/2 =
    雾格/可交互/已清理，eventType 0..8）；`step_buy` 请求 `u32` 回
    `{u32 status[,u32 step,u32 alreadyBuyStep,u32 canBuyStep]}`；`move` 请求
    `{u32 slotId,u32 flag}` 回 `{u32 result,u32 currentSlot,u32 step,u32 score,
    u16 slotCount,count×PM_PracticelandSlot,u16 fightFlag[,sc_fight_request]}`
    （客户端只接受 result 1/6，result=1 带战斗时置 `showFightReward=1`，
    `sc_fight_request` 战斗类型 0x1b）；`fight` 请求空回 `{u32 status,u32 field,
    u16 rewardFlag[,PM_RewardInfo],u16 fightFlag[,sc_fight_request]}`（status=1
    才读后续，静态 callers=0）；`exit` 请求空无应答体，仅清
    `challengeState=0`，结算由客户端读 map 的 score/scoreMulti/step/rewardView
    与 role 积分算出旧积分=`roleScore-scoreMulti*score-step*10`、所得=
    `scoreMulti*score+step*10`，服务端须先推 `0x56bc`/`0x27c0` 并刷新 mapinfo；
    `0x56bc` = `{u32 practiceScore}` 写 `TK_RoleData+0xa4`（现有 `0x27c0` 同字段）。
  - 客户端状态机：主界面按 `getCurrentLevel/getMaxLevel` 与 `practiceland` 战力
    列出 current-4..current+1 范围关卡（下一关战力不高于队伍战力时扩到
    current+2）；`PM_NodePracticelandLevelUnit::onButtonClick1` 对
    level>current+1 弹 21000145、`fightTimes==0` 走回调、level==current+1 直接发
    `challenge_level`、更低关弹 21000138 确认后发；`onButtonClick3` 用
    `PM_LayerBuyChance(id=5)` 发 `buy`，`onButtonClick1` 开
    `PM_LayerPracticelandShop`，`onButtonClick2` 开规则。地图
    `PM_LayerPracticelandMap::init` 从 CCB 格子节点按槽位 id 建
    `PM_NodePracticelandSlot`、从连线节点 `tag/100` 与 `tag%100` 建相邻图
    `std::map<int,vector<int>>`（布局/连线在 CCBI，不在配表）；`onSelectSlot`
    校验相邻与步数，`moveToSlot` BFS 路径并逐格耗步，`onMoveEnd` 对 state=1 弹
    `PM_NodePracticelandEvent`、state=2 发 `move(...,0)`；事件确认
    `makerSureMove` 发 `move(slotId,flag)`；`onButtonClick3` 用
    `PM_LayerBuyChance(id=6)` 发 `step_buy`，`onButtonClick5` 确认后
    `cs_practiceland_exit`；`onServerMsgRecv` 收 0x56c3 刷分数/倍率、0x56c5 刷
    步数、0x56c7 重绘并延迟 1.5s 播雾效、0x56cb 建 `PM_LayerPracticelandExit`；
    结算层用 `gui_train_over.ccbi`，当前格 eventType==2（BOSS）播 "win" 否则
    "lose"，按上式显示积分与 `rewardView`；商店层用 `gui_shop_trainplace.ccbi`
    加载 shop 61000 并监听 0x29ea/0x56bc/0x29d1。
  - 本地配表：`xml/practiceland` 15 行 id 1..15 仅 `name/power`（power
    50000,300000,1000000,5000000,10000000,100000000,1000000000,10000000000,
    30000000000,100000000000,300000000000,1000000000000,3000000000000,
    6000000000000,10000000000000）；`xml/practiceland_event` 9 行 id 0..8 仅
    `name/icon`（禁地守卫/战斗/BOSS/宝箱/小宝箱/生命药水/修行积分/积分加倍/
    随机奖励）；`xml/allbuy` id=5 costType=20008 `costArray=500,1000`、id=6
    costType=20008 `costArray=100,100,200,200,400,400,400,400,800,800,800,800,
    800,800,800,800,1600,1600,1600,1600,1600,1600,1600,1600,1600,1600`（26 档）；
    costType 20008 = 20008 钻石；`xml/shop/shop` ShopId=61000「修行商店」9 商品
    60001,60070,60002,60003,60004,60005,60006,60071,60072，`shop/goods` 全为
    MoneyType=14 修行积分、GoodsType=0，Price/BuyNum 依次 200/5、200/20、
    500/3、650/3、100/20、2000/2、3000/2、13000/3、15000/3；
    `description/currency` Type=14 修行积分（`pic_trainscore.png`），
    `item/item` 20132 Type=19 修行积分 Stack=999999，`decompose_book` 158 处
    20132 奖励（69×800、89×15000）。缺少棋盘布局/相邻边/初始槽位状态、
    事件效果与宝箱随机池/数量、积分与加倍倍率、守卫/BOSS 战斗阵容、
    每日重置/免费次数/购买次数与步数上限等机读数值。
  - 服务端现状与冻结结论：`generated_handlers.cpp` 9724–9831 共 8 条全为
    generated stub（注册 18318–18325）：`buy/step_buy` 写 4 个 0（status=0）、
    `challenge_level` 写 2 个 0、`exit` 无体、`fight` 写 `2×u32+2×u16` 全 0、
    `info` 写 6 个 0、`mapinfo` 写 `6×u32+2×u16` 全 0（空 reward/slot）、
    `move` 写 `4×u32+2×u16` 全 0（result=0 客户端不认）；无 `0x56bc` 推送、无
    map/slot/次数/步数状态、无 `sc_fight_request`；`Catalog`/`world.cpp` 未接入
    8 条请求，`frame.hpp`/`main.cpp`/vertical_slice/persistence_check 无本玩法
    断言。Role 仅有 `practiceland_point`（schema 已含，field 58、push 0x27c0），
    `OnShopBuy` 对 `kCurrencyPracticeland(14)` 已支持扣费/回推钱包，可读 shop
    61000 配置，但玩法本体数值/棋盘/战斗配表全部缺失且 `challenge_level` stub
    阻断进图，单玩家无法用真实数据闭环；8 条保留 generated stub，无代码/schema
    改动（仍 v85），575/538/401-855 不变。

- `PM_PuzzleManager` 宝可梦消消乐 11 条（请求 `0x59d9 info→0x59de`、
  `0x59df fight_dungeon→0x59e0`、`0x59e1 enter_dungeon→0x59e2`、
  `0x59e3 buy_count→0x59e4`、`0x59e5 buy_step→0x59e6`、
  `0x59e7 cube_move→0x59e8`、`0x59e9 cube_fight→0x59ea`、
  `0x59eb check→0x59ec sc_puzzle_update`、`0x59ed rank→0x59ef`、
  `0x59f0 stop_game→0x59f1`、`0x59f4 cube_reward→0x59f5`；切片 36 冻结）：
  - 入口：`xml/functions:133` type=844（0x34c，65 级、VIP1）激活
    `ccbfiles/gui_guide_elimination`，`xml/courtmoudle:26` 主城
    `obj_entrance_elimination.ccbi` unlocklv=65，`xml/function_rule:226`
    14 条中文规则；`PM_FunctionManager::taskFunctionJump` 0x34c 与
    `PM_LayerProvingMain::onFunctionClick` 置 autoJump=1 并发
    `cs_puzzle_info`，`TK_SceneLoading::initDataOnFrame` 启动即建 manager
    并发 info；`sc_puzzle_info` 的 `state`（1 地图 / 2 关卡内）驱动
    `showFunction` 创建 `PM_LayerPuzzleMap` / `PM_LayerPuzzleDungeon`。
  - 线序（`frame.hpp::ResponseCommandFor` 缺 `0x59d9→0x59de` +5 与
    `0x59ed→0x59ef` +2 两组非连续映射，其余 9 组 request+1；
    `protocol.yaml` 6863–6958 只记平面字段，漏嵌套循环/`readDungeon`/
    `sc_puzzle_update`/`PM_RewardInfo`/尾随 `sc_fight_request`，`check`/
    `cube_reward`/`fight_dungeon` response_fields 为空）：
    `info` 回 `{u8 state,u16 dungeonCount,dungeonCount×{u16 chapterId,
    u32 field1,u32 field2,u8 rankIcon},u8 freeCount,u16 buyCountCost,
    u8 canBuyCount,readDungeon}`，`readDungeon={u16 chapterId,u32 score,
    u8 energy,u16 energyBuyCost,u8 canBuyEnergy,u16 blockCount,
    blockCount×{u8 x,u8 y,u16 blockId},u16 scoreCount,scoreCount×{u16
    blockId,u16 count}}`；`fight_dungeon` 请求 u16 回 `{u8 status[,
    sc_fight_request,[胜利时 1×{u16 chapterId,u32,u32,u8 rankIcon}]]}`
    （战斗类型 0x1a，胜利进度入关卡列表并刷新）；`enter_dungeon` 请求 u16
    回 `{u8 status[,readDungeon]}`（status=0 置 state=2）；`buy_count` 回
    `{u8 status[,u8 freeCount,u16 buyCountCost,u8 canBuyCount]}`；
    `buy_step` 回 `{u8 status[,u8 energy,u16 energyBuyCost,u8 canBuyEnergy]}`；
    `cube_move` 请求 4×s8 回 `{u8 status[,u8 x1,y1,x2,y2]}`；
    `cube_fight` 请求 2×s8 回 `{u8 status[,u8,u8,sc_fight_request]}`；
    `check` 请求空回 0x59ec `sc_puzzle_update={u16 delCount,delCount×{u8 x,
    u8 y,u16 blockId},u16 mergeCount,×,u16 addCount,×,u16 specialCount,
    specialCount×{u8 specialType,u8 x,u8 y,u16 blockId},u32 score,
    PM_RewardInfo}`；`rank` 请求 u16 回 `{u16（丢弃）,u16 count,
    count×{u16 rank,u32 field1,string name,u32 icon,u8 sex,u32 score,
    u32 serverId,u8 vip,u8 flag,u16 level}}`；`stop_game` 回
    `{u8 status[,u16 scoreCount,scoreCount×{u16 blockId,u16 count},
    u32 score,PM_RewardInfo reward1,PM_RewardInfo reward2,
    u8 newRecordFlag]}`（1/2 显示全榜/个人新纪录）；`cube_reward` 回单个
    `PM_RewardInfo`；`PM_RewardInfo` 为 5×u32 + 道具行数组 + 精灵行数组。
  - 客户端状态机：`PM_PuzzleManager::initConfig` 只加载
    `xml/elimination/chapter`（0x29）与 `block`（0x2a）；
    `getDungeonState` 按 `chapter_openLevel` 与角色等级判显示态（负=等级
    不足并显示 `-state` 要求，0=需打守卫，正=已通关可进）；地图
    `PM_LayerPuzzleMap`（`gui_main_elimination.ccbi`）列 20 关、
    `onEnterClick` 按状态发 `fight_dungeon` 或 `enter_dungeon`，免费次数为 0
    且 `canBuyCount` 非 0 时弹 `gui_elimination_buychance` 确认
    `buy_count`；关卡层 `PM_LayerPuzzleDungeon`
    （`gui_chapter_elimination.ccbi`）把棋盘按容器 7 等分，应用
    `sc_puzzle_update` 的 DEL/MERGE/ADD/SPECIAL 动画并维护 pending 计数，
    init/交换/战斗后自动 `check` 发 `cs_puzzle_check`；相邻交换先本地检查
    3 连再发 `cube_move`+`check`，能量为 0 走 `showBuy`（`gui_elimination_
    buyenergy` 确认 `cs_puzzle_buy_step` 或 `cs_puzzle_stop_game`）；点击
    非宝箱方块发 `cube_fight` 进类型 0x1a 战斗；`onRankClick` 发
    `rank(chapterId)` 打开 `gui_elimination_chapter_rank`，`onRewardClick`
    发 `cube_reward` 打开 `gui_elimination_view_reward`；`stop_game` 后
    `openStopBox`/`showGameReward` 弹 `gui_elimination_over` 与
    `gui_elimination_reward`，`jump` 置 autoJump=1 重发 info 跳过地图；
    `calcScore` 用 `PM_PuzzleScore` 按 score 分组汇总 0/100/..500 档。
  - 本地配表：`xml/elimination/chapter` 3 行表头 TSV + 20 行
    `chapter_id 1..20 / zone_name / chapter_name / chapter_openLevel
    (65..255 step10) / chapter_img / chapter_imgLocked / chapter_guardImg /
    chapter_guardImgLocked`（仅名称与 banner/守卫图片路径）；
    `xml/elimination/block` 3 行表头 TSV + 14 行
    `block_id/name/img/bottom/sound/effect`（1 宝箱、101..108 八种 1 级、
    201/301/401/501/601 为 2..6 级通用方块，仅展示与音效/特效编号）；
    `xml/function_rule:226` 844 只有中文规则（每日 1 次免费+钻石购买、
    20 关先击败守卫且守卫战无消耗无收益、顺序解锁、默认 30 能量每移动 -1、
    能量可钻石买 1 次、3+同类横竖消除合成高级、点击消除单块、靠后关卡方块
    类型更少、高级方块积分/奖励更高、清盘与积分换算奖励入背包、非最低级
    5+ 大型特殊消除、宝箱落底自动消除且不可战斗）。全库无棋盘生成/初始盘面/
    掉率权重/积分公式/方块与关卡奖励/守卫阵容/次数与能量价格/排行重置数值
    表；`item/item` 20107..20130 为喂食方块，43024 只是「消除达人」道具
    文案，无关本玩法。
  - 服务端现状与冻结结论：`generated_handlers.cpp` 9914–10054 共 11 条全为
    generated stub（注册 18331–18341）：`buy_count/buy_step` 写 4 个 0；
    `check` 无体（无 0x59ec）；`cube_fight` 只写 status=0（缺 2 字节与
    `sc_fight_request`）；`cube_move` 写 5 个 0；`cube_reward` 无体；
    `enter_dungeon` 只写 status=0（缺 `readDungeon`）；`fight_dungeon` 无体；
    `info` 写 9 个标量 0（缺循环/`readDungeon`，且 state=0 阻断 `showFunction`）；
    `rank` 写扁平 12 字段；`stop_game` 写 6 个标量 0（缺两段 `PM_RewardInfo`
    与 score/scoreCount）。`Role`/`Catalog`/`repository`/`world.cpp` 与
    schema v85 无 puzzle 字段/盘面/次数/能量/进度/排行状态，
    `frame.hpp`/`main.cpp`/`vertical_slice`/`persistence_check` 零命中；
    玩法由服务端生成盘面并校验移动/消除/合成/特殊块、持有次数与能量、守卫
    战与关卡解锁、积分与奖励结算及全服排行，关键配表和全部状态缺失且多条
    应答不成帧，单玩家无闭环；11 条保留 generated stub，无代码/schema 改动
    （仍 v85），575/538/401-855 不变。

- `PM_ThemeBossManager` 主题BOSS/王者Boss 14 条（请求 `0x4845 info→0x4846`、
  `0x484f welcome→0x4850`、`0x4849 donate→0x484a`、`0x484b qte→0x484c`、
  `0x484d reward→0x484e`、`0x4851 process_reward_info→0x4852`、
  `0x4853 world_rank→0x4854`、`0x4855 log→0x4856`、
  `0x4857 rank_reward_info→0x4858`、`0x4859 show_history→0x485a`、
  `0x4895 discount_ticket_info→0x4896`、
  `0x4897 discount_ticket_active→0x4898`、
  `0x4899 discount_ticket_cancel→0x489a`、
  `0x489b discount_ticket_read→0x489c`；另推 `0x4848 sc_titleboss_world`、
  `0x485c sc_titleboss_first_role_info`；切片 37 冻结）：
  - 入口与客户端状态机：`PM_LayerHome::onResetWnd:1316` 无条件创建
    `PM_NodeThemeBossEntry`，无有效 `activityId(+0xb0)` 时用 commonconfig
    `themeboss_default_entry=ccbfiles/obj_entrance_themeboss0`；点击按
    `themeBoss_open_level=100` 或 `themeBoss_open_vip=3` 门控后发
    `cs_titleboss_rank_reward_info`+`cs_titleboss_info`，`info` 回包
    `endTime>serverTime` 才开 `PM_LayerMainthemeBoss`。
    `TK_SceneLoading::initDataOnFrame` 与 `PM_LayerHome::onEnter` 启动即发
    `cs_titleboss_welcome`：`homeEffectState` 0..3 驱动主城特效
    `Default Timeline/open/loop/close`，`activityId` 选择
    `themeboss_activity` 1..9 的入口/主界面/主城 ccb。`xml/function_rule:413`
    type 873（0x369）仅是主界面按钮 5 的帮助规则（每日精灵出击得分、捐献
    闲置装备/精灵得分相加、进度满后仍累计排名、奖励含代金券/限定称号/材料、
    自动过滤已强化/精炼装备与高资质已强化精灵）；`xml/functions` 无 873 行、
    `xml/activity` 无本玩法行，`xml/courtmoudle:18` type=201「世界BOSS」是另一套
    `world_boss*`。`titles` 36001–36010 needtype=36 仅按凤凰的怒火积分排名
    10000/500/500/200/100/50/10/3/1 描述 10 档限定称号，无奖励包配置。
  - 线序：14 组请求应答全部 request+1，`frame.hpp::ResponseCommandFor` 默认
    +1 可用、无缺口；`protocol.yaml` 7966–8092 只记扁平字段且漏档位/奖励/
    属性/日志/券两段行循环，两推送未登记。`info 0x4846` 为 8×u32
    （endTime、field、progress×100、donateScore、qteScore、qteRemain、qteMax、
    field）+u16 档位数+`count×{u8 typeId,u32 current,u32 target}`；
    `welcome 0x4850` 为 `{u32 homeEffectState,u32 activityId}`；
    `donate 0x484a` 为 `{u32 status[,u32 totalDonateScore]}`；
    `qte 0x484c` 为 `{u32 status[,u32 pointGain]}`；
    `reward 0x484e` 为 `{u32 status}`；
    `process_reward_info 0x4852` 为 `{u32 type,u16 count,count×{u32 id,
    u32 value,u32 state,PM_RewardInfo reward}}`（type1 存 `+0x78`、type2 存
    `+0x80`）；`world_rank 0x4854` 为 `{u32 field,u16 selfRank,String selfName,
    u32,u16 selfServerId,u32 selfScore,u16,u32,u8,u8,u16 count,count×{u16 rank,
    String name,u32,u16 serverId,u32 score,u16,u32,u8,u8}}`；`log 0x4856` 为
    `{u16 count,count×{u8 type,String actor,u16 itemCount,itemCount×u32 itemId}}`；
    `rank_reward_info 0x4858` 为 `{u16 count,count×{u32 rankStart,u32 rankEnd,
    PM_RewardInfo reward}}`；`show_history 0x485a` 为 `{u32 uid,u16 count,
    count×{u32,u32 bossId,u32 score,u16 attrCount,attrCount×{u8 attrType,
    u64 value,u64 value2},u32 startTime,u32 endTime}}`（属性最多显示 6 条）；
    `first_role_info 0x485c` 为 `{u16 count,count×{String name,u32,u16,u32,u16,
    u32,u8 titleMapId,u8 sexFlag,u32}}`；`world 0x4848` 推送为 `{u32 progress×100,
    u16 count,count×{u8 id,u32 current,u32 target}}`；`discount_ticket_info 0x4896`
    为 `{u32 selectorEcho,u16 activeCount,activeCount×{u64 ticketId,u32 configId,
    u32,u32,u32,u8 state},u16 usedCount,usedCount×同结构}`，
    `active 0x4898` 为 `{u64 ticketId,u32 status}`、`cancel 0x489a` 为
    `{u32 status}`、`read 0x489c` 为 `{u64 ticketId,u32 status}`；
    `PM_RewardInfo={u32 coin,roleExp,gerExp,gold,reputation,u16 itemCount,
    itemCount×{u16 itemTypeID,u16 itemLevel,u8 itemRank,u16 itemNum},u16 gerCount,
    gerCount×{u16 gerQuality,u16 gerLevel,u16 gerTypeID}}`。
  - 客户端行为：捐献弹层按 `themeboss_donate` 14 行显示 `point×count`，type1
    用 `getCanDonateItemNum` 过滤 `themeboss_equip` 白名单、模板星级/pink、
    rank=0、未使用、品质<2 的装备并累加数量，type2 用
    `TK_GerManager::getGerNumByStar` 统计精灵；`onConfirm` 发
    `cs_titleboss_donate(id,count)`，成功后客户端仅更新本地档位 current 并自动
    发 `cs_titleboss_log`。QTE 按随机箭头命中百分比查 `themeboss_qte` 累积阈值
    （14/28/42/58/72/86/100）得到 id 发 `cs_titleboss_qte`，成功后本地
    remain-1、score+point 并自动发 log。奖励面板 tab1/tab2 拉
    `process_reward_info(type)` 并点击发 `cs_titleboss_reward(type,rowId)`；
    tab3 发 `world_rank(1,1000)`，显示自身上榜行+列表及
    `rank_reward_info` 档位奖励预览。角色信息/聊天层发
    `show_history(uid)`，`PM_LayerThemeBossInfo` 展示 6 条属性+积分+起止时间；
    每日首次收到非空 `first_role_info` 弹 `PM_LayerThemeBossRoleInfo`
    （`gui_themeboss_show.ccbi`），并用本地 UserDefault `ThemeBossRole` 记当日。
  - 本地配表：`xml/themeboss/themeboss_activity` 9 行（id 1..9：凤凰的怒火/
    萌牛闹新年/黑暗の降临/海盗章鱼桶/谜拟丘/冰雪の守护/虎啸迎新春/乘龙破浪/
    烈兔闹新年，列 `id name ccb boss ccb2 ccb3 ccb4` 全为展示路径）；
    `themeboss_boss` 1 行（`id=1, spine_ger/37030_4/37030_4.skel`）；
    `themeboss_donate` 14 行（`id photo type star typeid pink title point red
    green BLUE`：type1 装备 star2..7+pink、typeid1..7、point 1/2/4/10/20/40/80；
    type2 精灵 star2..7+pink、typeid11..17、point 1/1/2/4/10/20/40）；
    `themeboss_equip` 308 行（`itemid typeid`，typeid1..7 分别 12/18/34/40/46/
    55/103 行，itemid 7111..10924，仅装备白名单）；`themeboss_qte` 7 行
    （14/16、14/24、14/32、16/40、14/32、14/24、14/16）；
    `voncher_description` 28 行（`id name item des price1 price2 sort`，id1..7
    为 6/30/50/100/200/500/1000 元直充券 37001..37007，id8..28 为 30..1000 元
    满减券 37008..37028，仅文案/道具 ID/原价与折后价）；commonconfig
    `themeboss_default_entry`、`themeBoss_open_level=100`、`themeBoss_open_vip=3`。
    缺活动开放时间/服务器选中活动、BOSS 血量与进度目标/折算、QTE 每日次数上限
    与重置、阶段/排行奖励数值与档位、历史记录与首杀名单、全服排行、捐献日志
    落库、代金券获取/钱包/有效期/支付核销联动。
  - 服务端现状与冻结结论：`generated_handlers.cpp` 11642–11872 共 14 条，
    除 `0x4895` 由 `World::OnTitlebossDiscountTicketInfo`
    （M44）返回空券列表 `{u32 0,u16 0,u16 0}` 外，其余 13 条全为 generated stub
    （dispatcher 18450–18463）：`info` 写 12 个标量 0（缺档位行且 endTime=0
    阻断主界面）、`welcome` 写 2×u32 0、`donate/qte` 写 `{u32 0,u32 0}`、
    `reward` 写 `{u32 0}`、`process_reward_info` 写 `{u32 0,u16 0,u32 0,u32 0,
    u32 0}`（缺 `PM_RewardInfo`）、`world_rank` 写 29 个扁平 0/空串（记录块
    展开错误）、`log` 写 `{u16 0,u8 0,"",u16 0,u32 0}`、`rank_reward_info`
    写 `{u16 0,u32 0,u32 0}`（缺 `PM_RewardInfo`）、`show_history` 写 11 个
    标量 0（缺属性/记录）、`active/cancel/read` 写 2/1/2 个 0。
    `Role`/`Catalog`/`repository` 与 schema v85 无 themeboss/代金券字段或表，
    `world.hpp` 仅有 M44 的 `kCmdTitlebossDiscountTicketInfo`，
    `frame.hpp`/`main.cpp`/`vertical_slice` 只有 30a3 空券断言、
    `persistence_check` 无本玩法 phase；玩法需服务端维护活动时钟/进度/BOSS
    血量、捐献校验扣除与积分、QTE 次数与分值、阶段/排行奖励、全服排行、历史/
    首杀与代金券钱包及充值核销，关键配表与全部状态缺失且多条应答不成帧，
    单玩家无闭环；13 条保留 generated stub，无代码/schema 改动（仍 v85），
    575/538/401-855 不变。

- `PM_ZoomMapManager` 世界地图/异兽入侵 9 条请求 + 3 推送（切片 38 冻结）：
  - 请求/应答：`0x5e25 time→0x5e26`、`0x5e27 info→0x5e29`、
    `0x5e2a boss_info→0x5e2c`、`0x5e2d refresh_info→0x5e2f`、
    `0x5e30 fight→0x5e31`、`0x5e32 evilEye→0x5e33`、`0x5e34 rank→0x5e36`、
    `0x5e37 rankReward→0x5e39`、`0x27a3 role_big_map_key→0x27a4`；其中 5 组
    为 +2 非连续应答，`frame.hpp::ResponseCommandFor` 未登记；另推
    `0x5e3a`/`0x5e3c`（无 body，客户端收到后重发 time+info）与
    `0x5e3b boss_update`。客户端另有未注册的 `sc_evilIrrupt_start/end` 死代码。
  - 入口与客户端状态机：`PM_LayerHome::onResetWnd:1311` 无条件创建
    `PM_NodeBigZoomMapEntrance`（CCB 按 `PM_CitySelectManager::getCityL()`
    拼 `obj_entrance_map_guandu%s.ccbi`），点击发 time/info/halls/shop/
    `cs_role_big_map_key(0,true)` 与 league rank，`0x27a4` 回包后创建
    `PM_LayerZoomBigMap`；Home `:922` 另按 `[startTime,endTime]` 控制活动
    入口 `PM_NodeBigZoomMapEntranceIntroduction`，`taskFunctionJump(0x356)`
    硬编码分支也可进入（Halls/Park 关闭按钮调用）。地图 `init` 读取
    `guandu_map.xml` 寻路并以 `sc_role_big_map_key` 的 u32 定位（0/无效时
    回退 350000 真新港口）。走到 Boss 事件点发 `cs_evilIrrupt_boss_info` 开
    `PM_LayerBossDetail`（`evilorg_bossType` 贴图 + 战力/HP/CD/参战玩家），
    其 fight 按钮发 `cs_evilIrrupt_fight(bossId)`；图层按钮分别发
    `refresh_info`（`PM_LayerBossDisplay`）、`evilEye`（`PM_LayerRader` 或
    3 秒雷达警告）、`rank(1)+rankReward`（`PM_LayerMapRanK` 三页签，翻页发
    `rank(page)`）；移动/关闭时发 `cs_role_big_map_key(point,false)`，并按
    `guandu_map` 的 buildingType 跳转其它系统。`onRuleClicked` 实际打开
    706 觉醒规则，`function_rule` 879 属 slice 25 保卫营地，均非本玩法规则。
  - 线序：`time {u32 startTime,u32 endTime}`；
    `role_big_map_key {u32 currentMoveId}`；
    `info {u32 myHonor,u16 myKillNum,u16 bossCount,bossCount×{u32 bossId,
    u32 bossTypeId,u32 pointId,u16 hpPercent},u8 evilEyeAbility,
    u8 lastActivityType,u16 killerCount,killerCount×fight_player}`；
    `boss_info {u8 status[,u32 bossId,u32 bossTypeId,u64 bossPower,
    u16 hpPercent,u32 fightCDTime,u16 count,count×fight_player]}`；
    `refresh_info {u16 count,count×{u32 bossTypeId,u16 killNum,
    u16 fighterCount,fighterCount×fight_player}}`；
    `fight {u8 status; 0→sc_fight_request+PM_RewardInfo+u32+
    (evilEyeAbility==0?u8:0)}`；
    `evilEye {u8 status[,u32 pointId]}`（`pointId%100==0` 开雷达，否则警告）；
    `rank {u8 totalPage,u16 killerCount,killerCount×fight_player,
    rank_self,u16 rankCount,rankCount×rank_row}`；
    `rankReward {u16 tierCount,tierCount×{u16 startRank,u16 endRank,
    PM_RewardInfo},PM_RewardInfo allMember,u16 myStart,u16 myEnd,
    PM_RewardInfo myReward}`；
    `boss_update 0x5e3b {u16 deleteCount,deleteCount×{u32 bossId,
    u32 bossTypeId,u32 pointId,u16 hpPercent},u16 updateCount,updateCount×
    同结构,u16 myKillNum,u32 myHonor}`。`fight_player={String roleName,
    u32 serverId,u16 level,u32 headId,u8 isMale,u8 vip,u8 svip,u8 title,
    u128 fightPower,u32 skinId}`；`rank_row={u16 rank,String roleName,
    u32 serverId,u16 level,u64 honor,u32 headId,u8 isMale,u8 vip,u8 svip,
    u8 title}`；`PM_RewardInfo` 同主题BOSS条目。
  - 配表：`guandu_map` 38 个 keyPoint + 104 条 Move 边，仅路点名/坐标与
    `buildingType`（普通 1 ×25、道馆 859 ×8、岔路口 90000、究极之洞 870、
    宝可梦塔 877、次元空间 851、精灵殿堂 860 各 1）；`evilorg/evilorg_bossType`
    7 行（type 1..7，仅 name/flag/img 贴图与 `pic_evilorg_boss.plist`）。
    缺活动开放周期、Boss 刷新点/时间/数量/类型、Boss 战力/血量/CD/技能、
    战斗结构与伤害/荣誉/击杀结算、最后一击与展示玩家记录、雷达次数/消耗/
    命中与 ability 获取、排行分页与全服玩家、三套 `PM_RewardInfo` 内容、
    地图当前位置持久化。
  - 服务端：`generated_handlers.cpp` 12970–13143 共 9 条全为 generated stub
    （注册 18555–18563），`protocol.yaml` 8998–9074 只列扁平字段且漏循环/
    `PM_RewardInfo`/`sc_fight_request`；`time` 恒 0 使活动结束、`info` 空
    Boss/荣誉/击杀、`role_big_map_key` 恒 0 丢位置、`fight` status=0 却缺
    整个战斗/奖励帧、`rank/rankReward` 缺行与奖励体；`Role`/`Catalog`/
    repository/schema v85 无地图位置/活动/Boss/击杀/荣誉/排行/奖励状态，
    `world.hpp`/`frame.hpp`/`main.cpp`/`vertical_slice`/`persistence_check`
    零命中；依赖多人共享 Boss/排行与完整活动战斗，单玩家无真实闭环；9 条保留
    generated stub，无代码/schema 改动（仍 v85），575/538/401-855 不变。

- `PM_WorldRankMatchManager` 冠军排位赛 18 条（切片 39 冻结）：
  - 请求/应答：`0x4651 ger_pos_list→0x4652`、`0x4653 ger_stand_up→0x4654`、
    `0x4655 ger_unload→0x4656`、`0x4657 ger_move_pos→0x4658`、
    `0x465a item_equip→0x465b`、`0x465c item_up_eqiup→0x465d`、
    `0x465e item_down_eqiup→0x465f`、`0x4660 diamond_eqiup→0x4661`、
    `0x4663 diamond_down_eqiup→0x4664`、`0x4665 rank_info→0x4666`、
    `0x4667 buy_times→0x4668`、`0x4669 rank_list→0x466a`、
    `0x466b fight→0x466c`、`0x466d refresh→0x466e`、
    `0x466f record_detail→0x4670`、`0x4674 record_list→0x4675`、
    `0x4676 role_detail→0x4677`、`0x4679 ger_detail→0x467a`；共 17 个命令号
    （`0x465a` 同时在 `ItemManager` 与 `PM_WorldRankMatchManager` 注册，
    generated_handlers 17628/18543 两条）。`sc_largefight_*` 还复用
    `0x48b0 sc_alphaGer_update`、`0x48b2 sc_alphaGer_up_fight`、
    `0x48b4 sc_alphaGer_down_fight` 与 `0x5b12 sc_largefight_item2_ger_down_equip`；
    `cs_largefight_rank_list` 客户端实际写 `{u32 1,u32 startRank,u32 count}`，
    `protocol.yaml` 列 4 参数（含 bool）不一致。
  - 入口：`PM_WorldRankMatchInterface::getFunctionType = 0x340`（832）；
    `xml/functions` type 832「冠军排位赛」120 级 VIP1，`xml/courtmoudle`
    type 832 unlocklv 120；`createEntryDialog` 返回 0，`createFunctionDialog`
    创建主面板。`onEntryClicked` 与 `TK_SceneLoading::initDataOnFrame:422`
    发 `0x4651 ger_pos_list`、`0x465a item_equip`、`0x4665 rank_info`；
    主面板/布阵/排行/战报/对比面板分别触发阵型、装备、刷新、购买次数、
    排行榜、战报、角色详情与 `cs_largefight_fight`。
  - 配表：`PM_WorldRankMatchManager` 构造函数只加载
    `xml/worldrankmatch_reward.xb`（table 9，30 行），字段仅
    `ranklevel/id/icon/bigicon/bg1/levelup/start/end/name/namepic/neednum`
    + 5 项排行奖励 + 5 项每日奖励；缺赛季开放/结算周期、匹配与三队对手
    生成、每场积分公式（规则只给主动胜 +20/负 -12）、晋级/降级赛触发与
    失败扣分、每日 2 点结算与领奖状态、全服/跨服分组与排行、购买次数价格/
    上限、刷新价格/免费刷新次数，以及称号发放与到期回收。
  - 客户端/服务端状态：规则 832 要求 3 支队伍、同队精灵不可重复、跨队
    装备不可重复使用、跨服匹配三场两胜、每日 10 次挑战/2 次免费刷新、
    前 200 名最强王者等；服务端 `Role`/repository/schema v86 无 3 队编成、
    largefight 独立装备槽或赛季/次数/积分/排行/战报/战报回放/领奖表；
    `include/pkq/world.hpp` 的 mode 2 注释与 `World::OnAlphaEquipUpEquip` /
    `World::OnAlphaEquipDownEquip` 明确 largefight 独立装备槽 mode 2 尚未建模并
    拒绝，`World::WriteAlphaEquipData` 的 world-rank 队伍精灵/位置字段恒 0。18 条全为 generated stub，单服单玩家无法形成跨服匹配/排行/
    结算闭环，保留 stub 并移入延期；无代码/schema 改动，基线 577/543/401-855
    不变。

- 符文争夺战（StoneWar）剩余 8 条（切片 40 冻结）：
  - 请求/应答：`0x2ab6 cs_plunder_compose {u32 composeID}→0x2ab7`、
    `0x2ab8 cs_plunder_get_target {u32 targetItemID,u32 chipSlot}→0x2ab9`、
    `0x2abb cs_plunder_fight {u32 roleID,u16 targetItemID,u8 chipSlot}→0x2abc`、
    `0x2abd cs_use_protect {}→0x2abe`、`0x2abf cs_buy_attacktime {}→0x2ac0`、
    `0x2ac2 cs_plunder_fight_ten {u32 roleID,u16 targetItemID,u8 chipSlot}→0x2ac3`、
    `0x2ac7 cs_plunder_multi_compose {u32 composeID,u8 times}→0x2ac8`，以及
    `TK_RoleData::cs_plunder_protecttime 0x2ac5→0x2ac6`；`0x2a95 cs_stone_info→
    0x2a96` 已于 M40 实现为 19 字节默认帧。`PM_StoneWarData` 另注册推送
    `0x2ac1 {u16 restAttackTimes,u32 nextRestTime}`。
  - 响应字段：`0x2ab7/0x2ac8` = `{u8 status,1 时 u16 count+count×StoneChips
    {u32 targetID,4×u16}}`；`0x2ab9` = `{u8 status,1 时 u16 count+count×
    FightTarget {u32 roleID,u8 isMale,u16 level,String roleName,u8 title,
    u32 head,u128 fightPower,u16 probabilityType,u8 robot}}`；`0x2abc` =
    `{u32 seq,u8 result}`，1 时携带完整 `TK_NetStructFight::sc_fight_request`
    +`u16 composeID`+3×u16+`u8 materialSlot` 进入 `TK_SceneGame`，2 时读
    `u16 count+count×sc_fight_request`+4×u16+u8 并弹购买次数；`0x2ac3` =
    `{u32 seq,u8 result}`，1 时读 `u16 count+count×u8`+`u16 composeID`+u32+u16+
    `u8 materialSlot` 打开 `PM_LayerStoneWarFightSweep`，2 时为购买次数提示；
    `0x2abe/0x2ac0` 均为 `{u8 status}`，status=1 后重发 `cs_stone_info`；
    `sc_plunder_projecttime` 读 `{u8 startHour,u8 endHour}`。
  - 入口：`xml/functions` type 205「符文争夺战」60 级 VIP1、`courtmoudle` type 205
    unlocklv 60；`PM_StoneWarInterface::getFunctionType=0xcd`，`onEntryClicked`
    与 `TK_SceneLoading` 发 `0x2a95/0x2ac5`；主面板选目标与槽位（0..4）后打开
    `PM_LayerStoneWarFight`，列表刷新/战斗/十连/合成/免战/购买次数分别触发上述
    请求。
  - 配表/状态：`PM_StoneWarData` 构造只注册应答回调，不加载专用配表；仅复用
    `functions/courtmoudle`、`item/item`（GenerateItemId 5001..5098：Type 39 碎片、Type 41/80–88
    符文、20030 免战契约；`onConfirmClicked` 只允许 Type 80–88）、
    `item/compose` 82 行、`role_vip_config`（`plunderrecovery=4` /
    各 VIP `plunderbuymax`）与 `role_level_limit`（`roleplunder=255`，与 60 级
    入口不一致）。缺初始/防守方碎片分布与掠夺掉率、目标池筛选刷新、攻击/保护
    次数上限与恢复周期、购买次数成本/上限、十连解锁与扫荡奖励、免战道具消耗与
    保护到期、开放时段及跨玩家战报状态；schema v86 无任何 StoneWar 表/字段，
    `World::OnStoneInfo` 仍固定输出全零 info 默认帧。8 条全为 generated stub 且
    依赖多于一名玩家的碎片/战斗闭环，保留 stub 并移入延期；无代码/schema 改动，
    基线 577/543/401-855 不变。

- 无尽深渊（type 203，内部类 `TK_LayerHuaRong` / `TK_NodeHuaRong`；切片 41 冻结）：
  - 请求/应答：12 个已登记请求号——`0x2c25 cs_hron_info`（`TK_EventManager` /
    `TK_LayerHuaRong` 双注册；开放回 `0x2c26 {u8 challengeTimes,u16 bestScore,
    u8 star,u8 isSelected,u32 maxBuff}`，未开放回 `0x2c27 {u32 beginTime}`）、
    `0x2c28 cs_hron_info_on`→`0x2c29 {u16 curDungeonNum,u16 attackAdd,u16 hpAdd,
    u32 morale,u16 dungeonID1,u16 dungeonID2,u16 dungeonID3,u16 havePassReward,
    u8 challengeTimes,u8 lastFightResult,u16 bestRank,u32 maxBuff}`（失败另有
    `0x2c2a {u8 reason 1..3}`，未登记）、`0x2c2f last_rank_list {u8}`→
    `0x2c30` / `0x2c31 cur_rank_list {u8}`→`0x2c32` 均为 `{u8 star,u16 count,
    count×{String name,u16 score,u32 roleID}}`、`0x2c39 buy {u8 buffType,u16
    moraleCost}`→`0x2c3a {u8 status,1 时 u8 unused+u32 morale+u16 attackAdd+
    u16 hpAdd}`（2..6 文案）、`0x2c43 fight {u8 slot 1..3}`→`0x2c44 {u8 result,
    1 时 u16 unused+TK_NetStructFight::sc_fight_request+sc_fight_reward}`（2..7
    文案）、`0x2c57 rank {}`→`0x2c58 {u16 bestScore,u16 rank}`、`0x2c60
    open_time {}`→`0x2c61 {u32 beginTime,u8 star,u8 isSelected}`、`0x2c6a
    succ_reward {}`→`0x2c6b`（`protocol.yaml` 只记 u8，实际 status=0 后还读
    完整 `TK_RewardData`）、`0x2c6d select {u8 difficulty}`→`0x2c6e {u8
    status}`、`0x2c6f pass {}`→`0x2c70 {u8 vipNeed,u16 levelNeed}`、`0x2c71
    reward_view {u8 star,u16 rounded}`→`0x2c72 {u8 status,1 时 u16 unused+
    TK_RewardData}`（protocol.yaml 请求/应答形状均错）。另 `0x2c73` 由
    `TK_NodeHuaRong::onSweepClick` 内联发出（无命名 cs 函数，未进
    protocol.yaml/stub_report，服务端无 Register）→`0x2c74 {u8 status,1 时
    u16 A+u16 morale+u16 count+count×TK_RewardData}`；无请求推送
    `0x2c4d sc_hron_stop {u16 bestScore,u16 rank}` 与 `0x2c76
    sc_hron_update_histroy {skip u8,u16 bestRank}`。
  - 入口：`xml/functions:78` type 203「无尽深渊」level 20 vip 1、
    `courtmoudle:21` unlocklv 20（`obj_entrance_huarong2.ccbi`）；
    `PM_AbssyInterface::getFunctionType=0xcb`，`onEntryClicked` 发 `0x2c25`，
    `createFunctionDialog` 建 `TK_LayerHuaRong`；`TK_SceneLoading`、
    `PM_NodeEntranceIndexUnit`、`PM_RefreshManager::functionAbyss` 发
    `0x2c25/0x2c60/0x2c6f`；`role_level_limit:16` 另有 `rolehuarong=25`
    与入口 20 级不一致。
  - 配表/数值：`function_rule:44`（type 705）只有规则文本（每天 8:00–24:00、
    4 难度 × 简/普/难三关、每日 3 次、每 10 关闯关奖励、勇气 +10/+15/+20、
    失败 +60、鼓舞加全体攻击/生命、最高 20 关解锁扫荡、每 10 关区间扫荡、
    扫荡按困难标准）；`huarong_dungeon` 192 行 = 4 难度块 ×（16 大道 +16 小道
    +16 险道），行内仅 Name/addMorale(10/15/20)/boss_postion 6 位掩码/
    dungeon_icon 有效，`Number/activeneedpass/costenergy/maxtimes/coin/
    exprole/expgeneral/dropitem1/dropitem2` 全 0，且 41 个 icon 虽都命中
    `xml/general` gertypeid，却无敌人等级/技能/阵容；规则/`huarong_pass_reward`
    （31 档 10..300，200 重复）/`titles` 6001..6025（`needtype=6` 困难最高
    30..300 共 25 档）按 300 关设计，与每路径仅 16 行及 `Number=0` 矛盾；
    `huarong_pass_reward` 只有阈值、`huarong_star_reward` 只有 4×前 10 名金币
    （10..500），无闯关/扫荡/成就的 `TK_RewardData` 内容；`maxBuff` 服务端
    下发但无表，客户端仅在 `PM_NodeHuaRongBuff::updateProgress` 硬编码
    10/20/30 勇气档与 +10/+25/+45% 试算；`vipNeed/levelNeed` 无障碍表；
    排名需跨玩家当前/上期榜与每日/赛季重置结算。
  - 状态/冻结结论：schema v86 无 hron 表/角色字段；12 条已登记命令全部落在
    `generated_handlers.cpp:14012-14146` / `15259-15305` / `15752-15762`
    （注册 `18624-18634`/`18720-18723`/`18756`，18 条记录含双注册与 2 个 null
    cmd 帮助桩），桩体形状错误（`cs_hron_info` 不回包、`cs_hron_select` 缺
    `0x2c6e` 状态、`cs_hron_fight` result=0），`0x2c73` 无注册；vertical_slice/
    persistence_check 零命中。缺关卡映射/敌人与奖励数据及跨玩家排行状态，
    无法形成真实战斗→推进→领奖→排行闭环；13 个请求（含 0x2c73）保留现状，
    不写空 handler，移入延期；无代码/schema 改动，基线 577/543/401-855 不变。

- 暗影竞技场（`xml/function_rule` 规则 10001；无 `xml/functions`/`courtmoudle` 入口，
  客户端内部类 `PM_ShadowPvpManager` / `PM_ShadowPvpMain`；切片 42 冻结）：
  - 请求/应答：12 个已登记请求——`0x4dcb cs_mirageRank_info`→`0x4dcc`
    `{u8 state,u8,u32,u16,u32,u16 count+count×p_mirageRank item,u16,u16}`、
    `0x4dcd cs_mirageRank_topRank`→`0x4dce` `{u16 count+count×item}`、
    `0x4dd0 cs_mirageRank_buyTimes {u8}`→`0x4dd1` `{u8 status,0 时 u8}`、
    `0x4dd2 cs_mirageRank_refresh`→`0x4dd3` `{u8 status,0 时 u16 count+
    count×item}`、`0x4dd4 cs_mirageRank_fight {u32}`→`0x4dd5` `{u8 status,0 时
    sc_fight_request+u32+u32+sc_fight_reward}`（protocol.yaml 只记 u8,u32,u32）、
    `0x4dd6 cs_mirageRank_task`→`0x4dd7` `{u16 count+count×{u16 id,u8 textType,
    u8 timeType,u32 args,u32 needNum,u32 alreadyNum,u8 state,PM_RewardInfo}}`
    （protocol.yaml 漏奖励负载）、`0x4dd9 cs_mirageRank_drawTask`（客户端实际
    请求无参数，protocol.yaml 记 u16 有误）→`0x4dda` `{u8 status}`、
    `0x4ddb cs_mirageRank_reddot`→`0x4ddc` 空、`0x4ddd cs_mirageRank_shop`→
    `0x4dde` 空、`0x4de0 cs_mirageRank_buy {u16,u16}`→`0x4de1` 空、
    `0x4de2 cs_mirageRank_record`→`0x4de3` `{u16 count+count×{u32,String,
    u8 isattack,u8 iswin,u16 score}}`、`0x4de5 cs_mirageRank_showRank`→
    `0x4de6` 空；item 形状 `{u32 roleID,u8,u16 level,u32,u8,String,u128,u16,
    u32,u32,u8}`。
  - 入口/状态：`xml/functions` 与 `courtmoudle` 无暗影竞技场条目；
    `PM_ShadowPvpManager` 构造 `state(+0x18)=2`、`getIsFunctionOpen` 为
    `state != 2`、`initConfig` 空实现，`PM_ShadowPvpMain::create` 关闭时只发
    `cs_mirageRank_info` 且无外部调用点；规则 10001 仅文本（幻影精灵上阵、
    积分排名、暗影水晶、前 1000 名每日 20:00 发奖、发奖前 10 分钟停战、14 天
    赛季 22:00 关闭 24:00 清空数据与水晶、排行榜 5000、奖章组合加成）。
  - 配表/冻结结论：`xml/mirage/` 仅 `mirage_expend` 4 行（幻影转化消耗
    22057/22058），`item/item:13453` 仅 30020 暗影水晶文本；缺排名奖励、任务与
    奖励内容、商店商品/价格、挑战/刷新次数与购买成本、积分增减公式、匹配池与
    跨玩家防守阵容、每日/赛季结算状态；schema v86 无 shadow/mirageRank 状态，
    12 条全为 generated stub（`generated_handlers.cpp:10879-11046`，注册
    `18399-18410`），vertical_slice/persistence_check 零命中；12 条保留 stub
    并移入延期，无代码/schema 改动，基线 577/543/401-855 不变。

- 华丽大赛旧实现 `PM_PerfectRaceInterface`（`cs_race_*` 12 条已登记 +
  `cs_race_auto_sign/auto_unsign` 2 条 null cmd；切片 45 冻结）：
  - 当前 `xml/functions:82` / `xml/courtmoudle:7` type 208「华丽大赛」45 级在
    `PM_FunctionManager::init` 只实例化 `PM_LayerKingRaceInterface`（协议前缀
    `cs_race2_*`，余量 7 条已在切片 20 冻结、M36 保留 `0x3481/0x3485/0x348b/
    0x3496` 基础帧）；`PM_PerfectRaceInterface` 没有任何构造调用点，
    `PM_LayerCourtMain::OnPerfectRaceClick`、`PM_RefreshManager::
    functionPerfectRace`、`TK_Layerkingrule::regestRaceInfo`、
    `PM_LayerCourtMain::regestRaceInfo` 都只按 0xd0 查询/转换
    `PM_LayerKingRaceInterface` 并注册 `0x3482`。
  - 旧实现 UI 层（`PM_LayerPerfectRaceApply/Main/Rule`、`PM_PerfectRaceEntrance`、
    `PM_LayerGroup*`、`PM_LayerFinalHistoryRecord`、`PM_LayerFinalRecordLive`、
    `PM_LayerRaceGuess`、`PM_LayerSelfRaceRecord`）虽仍以
    `PM_PerfectRaceInterface::typeinfo` 取数据源，但只能由其未实例化接口的
    `create*` 方法打开；旧协议线序：`0x3464→0x3465`（step/timestamp/
    PM_RacePos 列表/kingName/u32/u8/autoSign）、`0x3460→0x3461`（u8 index +
    PM_RaceFighter 列表）、`0x345c→0x345d`（step/group + PM_RaceRecord 列表）、
    `0x3469→0x346a`（pos + PM_RaceRecordWithPos）、`0x3473→0x3474`
    （PM_RaceRecord 列表）、`0x3462→0x3463 {u8 status}`、`0x346d→0x346e
    {u8 isOpen}`、`0x3475→0x3476`（u32,u32,u16 count+count×u32）、
    `0x3477→0x3478 {u8 status}`、`0x345e→0x345f`，以及 `0x3466 enter`/
    `0x3467 leave` 和 `cmd:null` 且客户端空体的 `cs_race_auto_sign/
    auto_unsign`。
  - 共用 `xml/race` / 规则 208 文案（互相矛盾）与 `reward` function_type=208
    七档排名奖励/`email_system` 1051-1058/1137/1142-1149；缺赛程/赛区/分组/
    淘汰榜/竞猜赔率/取消价格/邮件物品数量配置，schema v86 无赛季、报名、对阵、
    竞猜、战报或领奖状态；12 条已登记旧命令全部保留 generated stub，不写空
    handler、不接线；与切片 20 合并移入延期。

- 异星战场（`xml/functions` type 207「异星战场」、`courtmoudle:8` 入口、
  规则 207；内部类 `PM_WorldKingInterface` / `PM_WorldKing*` /
  `PM_LayerWorldKing*`；切片 44 冻结）：
  - 入口：`xml/functions:81` 50 级 / VIP6，`courtmoudle:8` 解锁 50 级；
    `PM_WorldKingInterface::getFunctionType=0xcf`（207），构造
    `direction=2`、`allowShow=1`，`onEntryClicked` 只校验
    `worldekill.xml` 的 level=40（与 functions 的 50 级不一致）后发
    `cs_alien_info`，VIP6 在报名界面校验。`PM_WorldKingConfigure` 只加载
    `xml/worldekill`（level/vip/rule + 20 条 kill 10..1000 称号奖励）；
    `reward` 有 reward_type=2 单块，含战场榜/击败榜/连胜榜 3 个 mark 共 48 条；
    `king_box` 属 `PM_SpriteKingInterface`，`king_buff`/`kingsever_help_content`/
    `kingup_help_content` 属其他 King 系列玩法，本模块不加载。
  - 请求/应答：`0x3521 info`（实发空参数）→`0x3522 {u8 isOpen,u32
    endTimestamp,u8 groupID,u8 isSign,u8 leftTimes,u16 count+count×fighter,
    u32 resetTimestamp,u16 resetNeedGold,u8 totalTimes,u8 price,u16 groupNum}`，
    fighter `{u32 roleID,u128 fightPower,u8 isMale,u8 title,u32 head,
    u16 level,String roleName,u32 rank,u16 serverID,u8 hpPercent,
    u32 canBeAtkTime,u16 killContinuousNum,u8 vip}`；
    `0x3524 first_five {u16}`→`0x3525 u16 count+count×fighter`；
    `0x3527 kill_num_rank {u8,u8}`→`0x3528 u16 count+count×Fighter2`
    （`{u32 roleID,u128,u8,u8,u32,u16,String,u32,u16,u16 killCount,u8}`）；
    `0x352a kill_continuous_rank {u8,u8}`→`0x352b u16 count+count×Fighter3`
    （同上但 `u16 muiltKillCount,u8 isInContinuous,u8 vip`）；
    `0x352d guess_info`→`0x352e {u32 guessCoin,u8 guessType,u32 oddNum,
    u32 evenNum,u16 count+count×u32}`；`0x352f guess {u32,u8}`→`0x3530
    {u8 status}`；`0x3531 reset`→`0x3532 {u8 status,0 时 u32 resetTimestamp+
    readFightersOnly(u16 count+count×fighter)}`；`0x3533 fight {u32,u16}`
    →`0x3534 {u8 status,1 时 u16+sc_fight_request+u16 newRank+u32+
    readFightersOnly+u16+u16}`；`0x3535 sign`→`0x3536 {u8 status}`；
    `0x3537 self_record {u8,u8}`→`0x3538 {u16 count+count×{u8 atkOrDef,
    u8 isWin,String enemyName,u16 newRank,u64 replayUID,u32 timestamp}}`；
    `0x3539 record {u8,u8}`→`0x353a {u16 count+count×{u8 type,u8 winIsAtk,
    String atkName,String defName,u16 muiltKillCount,u16 killCount,
    u64 replayUID,u32 timestamp,两段奖励列表各 u16 count+count×{u16 id,
    u32 count}}}`；`0x353e self_fight_replay {u64}`→`0x353f sc_fight_request`、
    `0x3540 fight_replay {u64}`→`0x3541 sc_fight_request`；
    `0x3543 leave` 无应答；`0x3545 view_other {u32}`→`0x3546
     TK_DataTeamCompare::read(false)×2 + readPosList×2`；
    `0x3547 view_other_dtl {u32}` 无消费应答；`0x3548 buy_times {u8}`
    →`0x3549 {u8 status,0 时 u8 leftTimes}`；`0x354a active`→`0x354b
    {u8 status}`；`0x355f self_rank`→`0x3560 {u8 isSign,u32 continuousRank,
    u32 killNumRank}`；未登记推送 `0x3523 sign_info {u8 needVipLevel,
    u16 needLevel,u8 isSign,u32 signEndTimestamp}`、`0x353d {u8 leftTimes,
    u32 restoreTimes}`、`0x3542 readFightersOnly`、`0x3544` 空负载。
  - 冻结结论：规则 207 为每 7 天一轮、第 6 天战区三榜前 3 进至尊杯（规则
    702）、随机战榜/挑战换位/败者末位/胜方血量继承/15 秒保护/战术重置/
    连胜/结束后邮件奖励/23:50 竞猜截止；缺赛季时钟、战区匹配、初始排名池、
    阵容快照与血量/保护状态、重置消耗、次数与购买/恢复、竞猜与至尊杯资格
    同步等配表/状态，schema v86 无任何 worldking/alien 字段；19 条全为
    generated stub（`generated_handlers.cpp:12299-12503`，注册
    `18503-18521`），其中 info 桩空应答、fight/reset/view_other 线序不符、
    多条漏读 signed char 参数，vertical_slice/persistence_check 零命中；
    必须多玩家/跨战区与赛季结算，单服单玩家无法闭环，19 条保留 stub 并移入
    延期，无代码/schema 改动，基线 577/543/401-855 不变。

- 跨服公会战与公会副本（`xml/functions` type 405「跨服公会战」/ 规则 405
  「最强公会赛」与 type 408「公会副本」；内部类 `TK_UnionWarDataManager` /
  `TK_LayerUnionWar` / `TK_LayerUnionWarMain` 与 `TK_UnionChapterData` /
  `TK_UnionChapterConfig` / `TK_LayerUnionChapterMain`；切片 43 冻结）：
  - 入口：两项均不在 `xml/courtmoudle`，而是 `TK_LayerUnionMain::init` 内的
    子节点（`TK_NodeUnionWarEntry` query 0x195 / `TK_NodeUnionChapterEntry`
    query 0x198），门槛 30 级；`TK_NodeUnionChapterEntry::onEntranceClicked`
    还要求 `hasUnion` 且公会等级 ≥2，服务端 `Guild.level` 恒 1 且无升级路径，
    入口直接不可达。跨服公会战规则 405 要求成员 ≥20、会长/副会长报名、
    选 20 人跨服随机匹配（2 天一周期）。
  - 公会副本协议：`0x35a0 open_state`→`0x35a1 {u16 count+count×{u32
    chapterID,u32 status},u32 attackTimes,u32 buyPrice,u32 buyPriceTimes,
    u32 buyLeftTimes,u32 currentChapterID,u8 haveReward}`；
    `0x35a3 boss_info`→`0x35a4 {u32 chapterID,u16 count+count×{u32
    bossIndex,u64 maxHP,u64 curHP}}`（yaml 只记 u32,u16）；`0x35a6
    attack_boss {u32}`→`0x35a7 {u8 status}`；`0x35a8 select_instance
    {u32}`→`0x35a9 {u8 status}`；`0x35aa reward_info`→`0x35ab {u8 state,
    u16 count+count×{String,u32,TK_RewardData,u8},TK_RewardData,u16 count2+
    count2×{u32 roleID,String roleName,u32 killNum,u64 damage}}`（yaml 只记
    u8,u16,u16）；`0x35ac get_reward` 客户端实写单个 u32 下标（yaml 记两个
    u32）→`0x35ad {u8 status,1 时 family_instance_reward}`（yaml 只记 u8）；
    `0x35af buy_attack_time {u8}`→`0x35b0 {u8 status,1 时 u32 attackTimes}`。
  - 跨服公会战协议：`0x3585 info`→`0x3586 {u8 status,1 时 u16+u8 state+
    u8 isSign+u16 signNeedNum+u16 period+6×u32 五段时间/scoreCount+5×u16
    getStars/attackTimes/attackTimesUsed/defendTimes/defendTimesUsed+
    u32 nowRank+3×u16 winScore/eqScore/loseScore}`；`0x3587 sign` 客户端实写
    `u16 count+count×u32`（yaml 记空）→`0x3588 {u8 status}`；`0x358c
    fighter_info`→`0x358d` 左右两侧各一组 `u16 count+count×{u32 familyID,
    u32 serverID,String,u32 star,u32 worldRank,u16 fighterCount+count×{u32
    roleID,String,u8 familyTitle,u8 isJoinWar,u8 attackTimes,u8 defineTimes,
    u8 roleStar,u32 head,u8 title,u8 isMale,u16 level,u128 fighterPower}}`
    （yaml 只扁平一项）；`0x358e attack {u32 serverID,u32 familyID,u32
    roleID}`→`0x358f {u8 status,1 时 u64+u8+sc_fight_request}`（yaml 只记
    u8）；`0x3590 result`→`0x3591 {u8 status,1 时 u16 count+count×{u8
    fightResult,u16 winStar,u16 emStar,u32 nowRank,u32 oldRank,u32
    enemyServerID,String}}`；`0x3593 get_fight_record_list`→`0x3594 {u8
    status,1 时 u16 count+count×{u8 winStar,u8 result,3×String,u64 recordUID,
    u32 attackRoleID,u32 defenderRoleID}}`（yaml 只记 u8）；`0x3597 replay
    {u64 recordUID}`→`0x3598 sc_fight_request`（yaml 记空）；
    `0x3599 get_fighter_history {u32}` 客户端应答号自设 0x3599，而管理器注册
    0x359a 由 `TK_LayerUnionWarMain` 读 `u16 count+count×record`；`0x35b2
    get_fighter`→`0x35b3 {u16 count+count×u32}`（yaml 只记一项）；
    `0x35b4 select_fighter` 客户端实写 `u16 count+count×u32`（yaml 记空）
    →`0x35b5 {u8 status}`；未登记推送 `0x359a` 历史列表、`0x359c {u8
    isSign}`、`0x359b {u32,u32,u16,u8+可选 record}`。
  - 配表/冻结：`xml/union/union_dungeon` 40 副本×8 boss（320 行、101 个唯一
    boss id，仅 id/name/ico/description 占位，无血量/等级/阵容/技能/奖励），
    `union_level_exp` 8 级阈值但服务端公会等级恒 1，`unionwar_report_richbox`
    仅战报富文本；缺全部分配/次数/购买价格/奖励/Boss 数值、公会副本共享状态、
    公会战五段时间/匹配/参战名单/星级积分/排行奖励/战报。schema v86 仅有
    `guild`/`guild_member` 与基础公会命令，无任何 unionchapter/unionwar 状态；
    17 条全为 generated stub（`generated_handlers.cpp:16907-16987` 注册
    `18836-18842`、`17384-17544` 注册 `18878-18887`），vertical_slice/
    persistence_check 对 familyfight/unionchapter/unionwar 零命中；17 条保留
    stub 并移入延期，无代码/schema 改动，基线 577/543/401-855 不变。

- A3a 残留冻结（M46m，`M18_GROWTH.md` §4.48、`M46_BATTLE_SKILL_RESEARCH.md`
  §8.40）：
  - `38075` 炼炎诅咒主动技能目标重定向：skill 文本只写“被诅咒的单位只会攻击
    自己的队友，持续 2 回合（无队友时不生效）”；引擎已把诅咒单位整回合替换为
    随机普攻己方队友（无队友回退正常行动，自测 3503 锁定）。客户端只回放服务端
    战斗日志、不提供目标重定向规则，若把必杀/AOE 改打队友会反转治疗/增益语义
    且无官方回放证据，故只保留现有普攻队友语义，不扩展主动技能重定向。
  - `0x4DBD` 幻影奖章面板：`cs_mirage_gerlist 0x4DBD` 已由 M47
    `OnMirageGerList` 实现（schema v58 `role_mirage_team`）；`sc_miriage_gerlist`
    `sc_mirage_standup` 成员块内层 `extraCount` 在客户端无任何 `SerBuffer::Read`，
    `PM_LayerTeamShadowMedal` 读取的 `+0x28/+0x2c/+0x30` 恒零，服务端恒发
    `extra=0` 已覆盖全部可观察语义，不新增独立幻影奖章协议/持久化。
  - `cs_medal_up` / `cs_medal_break` / `cs_medal_destroy` 成本：客户端反编译
    静态 callers=0（M46 §8.32），无真机/官方响应可取证；保留现有图纸扣费、
    等级上限 100、break 返 1 张图纸的实现，不写新猜测分支，待有入口证据再调整。
