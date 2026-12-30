# 自建服务端与跨端客户端 —— 产品需求文档（PRD）

| 项 | 内容 |
|---|---|
| 产品名称 | **去皮自建版（PKQGO Rebuild）** |
| 文档状态 | v1.0 |
| 目标读者 | 产品决策者、C++ 服务端开发、TypeScript/Cocos 客户端开发、工具链开发、代码 Reviewer |
| 配套文档 | [TASKS.md](./TASKS.md)（可 Review 任务拆分）、[CODING_STANDARDS.md](./CODING_STANDARDS.md)（Google C++ 规范落地） |
| C++ 上位规范 | <https://zh-google-styleguide.readthedocs.io/en/latest/google-cpp-styleguide/contents.html> |

---

## 1. 背景、问题与产品目标

### 1.1 背景与痛点

去皮（《去吧皮卡丘 / 热血精灵王》）现有服务端已覆盖大量协议与持久化逻辑，但整体落地与验收方式存在四个根本问题：

1. **客户端被二进制绑定**：核心验收依赖原版 arm64 APK、`libgame_fixXX.so` 补丁链、Frida 登录伪造与 UI 注入。任何新平台（Web、原生新 APK、小游戏）都无法复用这条链路。
2. **代码结构不可控**：服务端领域逻辑堆积在超大单文件与批量生成的空桩中；协议索引（自动提取的 `protocol.yaml`）存在丢循环/分支、参数被逗号切碎、应答号误记等缺陷，不能直接当真源。
3. **模块之间高耦合**：玩法之间直接互相改状态、全局 Manager 互调，新增一个玩法会波及主城、背包、推送顺序，Reviewer 无法在小范围内看懂一次改动。
4. **表现与逻辑混在一起**：原版 5 万+ 方法包含 CCB 自定义 Loader、Spine 自定义动作和内存偏移逻辑；逐行翻译伪代码既不可读也无法跨端。

### 1.2 产品愿景

用**完全自有、可读、可测的 C++20 服务端代码**承载 §3 定义的核心玩法；用**一套跨端 TypeScript/Cocos 客户端代码**在 **Web、原生 APK、微信小游戏** 上**忠实还原原版竖屏视觉与交互表现**。后续玩法以**标准插件模块**形式接入，服务端和客户端都做到：

- **每个模块边界清晰、独立开关、独立测试**；
- **每个实现任务都能拆成 Reviewer 可在 20～40 分钟内审完的小 PR**；
- **运行时不再依赖 REA 逆向补丁、Frida 注入或原版 `.so`**（逆向资料只作只读规格参考与离线验收对照）。

### 1.3 产品成功度量（上线 / 冻结验收口径）

| 维度 | 目标指标 | 度量方式 |
|---|---|---|
| A 核心闭环 | 新号闭环（登录→选服/建角→主城→获取精灵/装备→养成→编队→副本战斗→结算/掉落→重登保持）在 Web/APK/小游戏三端 100% 通过 | 自动化黑盒 + 三端真机/浏览器验收记录 |
| 状态与持久化 | 已提交状态在进程 SIGKILL 后 100% 保留；无“已推送但未落库”的假账 | 自动 SIGKILL 故障注入测试、事务 Outbox 审计 |
| 自有代码纯净度 | 新服务端/新客户端运行时代码 0 行来自反编译粘贴、0 个 Frida 脚本、0 个 SO patch 依赖 | 代码审计、打包产物清单检查 |
| 开放入口无假桩 | 首期开放玩法入口对应的服务端 handler 空桩数 = 0；未知/未开放命令不被伪造为全 0 成功应答 | 模块注册审计 + 服务端未实现命令指标为 0（针对开放入口） |
| 还原保真度 | 首期界面闭包内的核心面板视觉结构与原版对齐（坐标/九宫格/字体/Spine 挂点一致，容差内通过区域截图对比） | 截图区域对比报告（屏蔽动态数字/时间） |
| 可插拔扩展 | 新增一个标准玩法模块时，不修改任何其他玩法模块的内部源码；跨模块违规 include = 0 | CI 依赖边界检查（CMake target 隔离 + 静态扫描） |
| 可评审性 | 合并 PR 中 100% 满足 §8 评审规模红线；超出规模未拆分的 PR 合入数 = 0 | CI PR diff 规模门禁脚本 |

---

## 2. 目标用户与核心场景

### 2.1 目标用户

1. **自建服玩家**：希望通过浏览器、安卓安装包或微信小游戏直接游玩，体验与原版主流程一致；不要求接触渠道 SDK。
2. **服主 / 自建运维者**：希望单二进制 + 单目录数据即可启动和备份；能方便地开关玩法模块、热更数值配表。
3. **模块开发者**：在明确的目录白名单和接口契约内开发新玩法或补全切片，不需要通读整个项目历史。
4. **代码评审者**：优先看到小切口、纯逻辑、带测试的 PR；先看接口（头文件/契约）再看实现；能拒绝一切越界改动。

### 2.2 核心用户场景（User Journeys）

- **场景 S1 — 新号第一天主流程**：玩家打开 Web（或安装 APK / 进入小游戏）→ 注册或登录自有账号 → 选择区服/创建角色 → 进入原版竖屏主城 → 领取免费扭蛋 → 精灵上阵与升级 → 挑战第 1 章副本并观看忠实还原的战斗回放 → 领取星箱奖励 → 关闭客户端重新进入，所有等级/货币/道具完整保留。
- **场景 S2 — 核心养成与经济循环**：玩家在背包查看/穿戴装备、分解多余道具；在精灵面板升星/进阶；在商店购买体力或材料；领取邮件附件与日常任务奖励；服务端货币、背包数量、战力实时一致刷新。
- **场景 S3 — 多端无缝接续**：玩家上午在 Web 玩一半关掉，下午在手机上用 APK 或微信小游戏登录同一账号，通过 resume/token 恢复会话并进入同一角色，看到的角色状态完全一致。
- **场景 S4 — 新玩法可插拔接入**：开发者按 `modules/<feature>` 和 `features/<feature>` 模板新增一个玩法；只修改该玩法目录、配表文件和一行模块注册清单（及资源 Bundle 配置），在配置 `feature_flags` 中启用；关闭开关后服务端拒绝对应请求、客户端隐藏入口。
- **场景 S5 — 对照验收与退役补丁**：A 核心切片完成后，用同一批测试场景跑自研客户端，与原版 arm64 客户端的协议回包和面板截图对照；通过后退役对应的 Frida 注入脚本和 `.so` 补丁步骤（原版客户端仅保留为只读对照工具直至全部退役）。

---

## 3. 产品范围与边界定义

> 本产品的功能范围由下面三张自包含清单唯一决定：**首期核心可玩清单（§3.2，必做且开放入口）**、**准入验证后开放清单（§3.3，先做闭环测试再决定开放与否）**、**明确不实现清单（§3.4，不建入口、不写业务实现）**。  
> 范围判定的唯一标准是：**在单进程单世界（100 CCU）下，玩家从正常入口进入 → 执行操作 → 战斗或结算 → 落库 → 重启后状态仍在**。任何仅在原版客户端修改二进制后才能打开、或只有查询包没有主循环的包，都不算可开放玩法。

### 3.1 平台与工程包含范围

1. **C++20 自建服务端**：实现 §3.2 功能的二进制协议、战斗结算、SQLite 持久化、配表加载、账号会话、WebSocket（WSS）与 HTTP 网关；保留可选 TCP 监听端口供只读对照测试使用。
2. **跨端自研客户端**（Cocos Creator 3.8 LTS + TypeScript）：
   - **Web**：现代桌面与移动浏览器（Chrome / Edge / Safari 近期稳定版）。
   - **APK**：原生 Android 包（arm64-v8a，minSdk 24+、targetSdk 满足当期上架要求）。
   - **微信小游戏**：作为游戏本体的社交平台形态。
3. **离线工具链**：`.xb` 离线解密与 UTF-8 归一/结构校验/生成 C++ 表结构；`.pvr.ccz`、`.plist`（含旋转与裁剪偏移）与 `.ccbi` v5（含自定义 Loader/时间轴）离线转换为 `ui.json` 与带 SHA-256 的资源清单。
4. **自动化验收体系**：GoogleTest、Python 黑盒协议/持久化/SIGKILL 测试、TypeScript 无头客户端 E2E、字节级 Golden 测试、界面截图区域对比与三端冒烟测试。

### 3.2 首期核心可玩清单（必做，验收通过后开放入口）

以下 15 个功能域在首期实现并开放正常入口。表中列出的命令号为对齐线序的代表命令，开发时以逐条 Golden Hex 核对为准，**严禁顺手实现 §3.4 中已排除的同 owner 命令**：

| # | 功能域（对应服务端目录） | 明确包含的子功能与代表协议 | 核心闭环验收 |
|---|---|---|---|
| 1 | 账号与会话（`account`） | 邮箱密码注册（开关 `allow_open_registration`）与登录、Argon2id、Token 恢复（`resume`）与登出吊销、心跳、单账号单活踢下线；管理员 CLI 建号；原版登录握手适配（`cs_version`、`cs_account_login`、`cs_account_heart`） | 无 SMTP 可注册登录；重连恢复角色；新连接踢掉旧连接；吊销后拒绝登录 |
| 2 | 区服、建角与引导状态（`role`） | 区服列表/选服/退出；角色创建与名称校验（`cs_account_create`、`cs_rolename_check`）；初始精灵选择（`cs_role_select_ger`）；新手引导状态读写（`cs_role_get_guide_state` 等 4 条） | 一区服一角色；初始精灵选择落库；引导标记重登保持 |
| 3 | 主城与角色信息（`role` / `home`） | 角色摘要（等级/经验/金币/钻石/体力/徽章/VIP，`cs_role_info`）；主城建筑等级（`0x5141 → 0x5142`）；购买体力与金币兑换（`cs_role_buy_energy`、`cs_role_multi_buy_energy`、`cs_role_buy_coin_value`）；角色转生（`cs_role_can_transmigration`、`cs_role_do_transmigration`） | 货币/体力扣除与奖励同事务；经验分母来自等级曲线表；建筑等级与数据库一致 |
| 4 | 背包与道具（`bag`） | 背包查询（`cs_item_bag`）、道具使用（按已审计物品 Type 逐个接入）、出售/分解（`cs_item_decompose` 等）、堆叠拆行（含 Type-105）、批量与钻石合成（`cs_diamond_combine`、`cs_diamond_batch_combine`）、自动强化材料操作、每日活跃奖励（`cs_daily_get_list`、`cs_daily_draw`） | 数量永不为负；同次命令扣物与发奖原子生效；Type-105 多行 UID 不串；`0x2987`/`0x298d` 不做 |
| 5 | 装备与特殊装备（`equip` 及独立子目录） | 普通装备穿戴/卸下/强化；Z 装备进阶与洗练确认（4 条）；专属装备标记与升级（`cs_exclue_equip_*` 2 条）；阵型装备精炼与效果（`cs_formationequip_*` 4 条）；飞机装备穿戴/卸下/批量合成（4 条）；Alpha 装备与芯片/神装已落地子集（14 条：背包、镶嵌、强化、升阶、洗灵等） | 槽位归属唯一；洗练未确认前不改正式属性；明确不做 `cs_alphaGer_level_up 0x48b5` |
| 6 | 精灵养成与阵容（`ger` / `lineup`） | 精灵列表/详情、经验果升级；**核心阵容上下阵与调位**（`cs_ger_standup`、`cs_ger_unload`、`cs_ger_move_pos`、`cs_ger_pos_list` 等 `TK_TeamData` 9 条）；普通/批量升星（`cs_ger_batch_uprank` 等）、二次升星与转生（`cs_ger_second_*`）、闪光/分支进化（`cs_pinkger_*`）；形态交换（`cs_ger2_exchange`）；觉醒（`cs_awake_*`）、结晶（`cs_crystal_*` 3 条）、皮肤（3 条 + 物品解锁推送）；精灵合成/Mega/镜像转换（`cs_combine_*` 8 条）；队伍标签与图标（`cs_ger_*tag*` 5 条）、幻影队伍（`cs_mirage_*` 4 条） | 材料校验齐全（非上阵/非重复 UID/品质门槛）；进阶后旧 UID 的装备与阵容引用同事务迁移；`0x28f6` 死协议与魂装 7 条洗练命令不做 |
| 7 | 训练师与宠物培育（`trainer` / `pet_raise`） | 训练师天赋（`cs_talent_*` 4 条）、专精与战斗技能（`cs_trainerprof_*` / `cs_trainerProf_*` 5 条）、特训（`cs_trSpecial_*` 3 条）；饲育产蛋/孵化/加速（`cs_trainerRear_*` 5 条）；宠物养成（`cs_petRaise_*` 15 条：喂养、进化、冒险、解锁场地、结算）；平衡训练师（`cs_balancetrainer_*` 2 条）；训练师形象卡（`cs_tvcard_*` 2 条） | 时长计算可注入时钟测试；随机属性/进化结果可注入种子复现；消耗与属性变化重登保留 |
| 8 | 商店、扭蛋与签到福利（`shop` / `gacha` / `sign`） | 扭蛋免费信息/单抽/多抽（`cs_box_item*`、`cs_box_free_*`）；商店列表/刷新/限购购买（`cs_box_shop*`、`cs_role_newLimit_*`）、券礼包（`cs_box_ticket_*` 2 条）；普通签到（`cs_sign_reward*`）与新签到/累计/补签（`cs_dSign_*` 9 条）；七日任务奖励（`cs_maintask_draw/info`）；活动列表与查询（`cs_activity_get_list`、`cs_activity_info`）与体力活动（`cs_activity_energy`、`cs_role_get_energy`） | 限购次数跨重启保留；抽卡权重可注入种子测试；签到幂等防重领；充值占位活动不开放扣钻假入口 |
| 9 | 邮件、好友、聊天与排行查询（`mail` / `friend` / `chat` / `rank`） | 邮件列表/详情/附件领取/删除/未读数（`cs_hist_get_list`、`cs_mail_*` 5 条）与后台发信；好友列表/申请列表/互赠体力/好友探索（`cs_friend_*` 7 条）；世界聊天与最近聊天（`cs_talk_world`、`cs_talk_recent_list`）、喇叭列表（`cs_trumpet_recent_list`）；排行榜类型/榜单/搜索（`cs_rate_class`、`cs_rate_info`、`cs_rate_search` 3 条） | 附件只领一次且入包同事务；聊天 `familyTitle`/`roleTitle` 按原协议缺省发 `0xFF`；榜单排序稳定 |
| 10 | 任务成就、图鉴、宝典与奖章（`task` / `pokedex` / `handbook` / `medal`） | 任务/日常/成就共用协议（`cs_task_get_info 0x4E87`、`cs_task_operate 0x4E89`、`0x4E8C` type 3 推送；`xml/task` type 3 成就 205 条服务端判定）；主线任务领取；图鉴奖励（`cs_gather_manual_*` 3 条、`cs_gather_get_list`）；精灵宝典与图鉴册（`cs_gerBook_*` 10 条、`cs_pkqBook_*` 2 条）；奖章（`cs_medal_*` 11 条，按服务端已审计行为对齐） | 只有已接入真实事件来源的任务条件才显示可领进度；未建模来源按既有 `(status=2, value=0)` 口径不伪造达标；领奖幂等 |
| 11 | 主线冒险关卡（`dungeon`） | 章节与关卡信息（`cs_battle_info`）、普通/精英挑战与进度（`cs_battle_challenge`、`cs_battle_elite`、`cs_battle_progress`）、精英刷新（`cs_battle_elite_refresh/get`）、关卡次数重置（`cs_battle_reset_dungeon 0x27EB`）、**三星扫荡**（`cs_battle_dungeon_raids 0x27E6`，要求三星通关、扣体力与次数）、星箱与 Boss 奖励（`cs_battle_star_reward`、`cs_battle_obtain_boss_reward`） | 输赢扣体力与次数口径正确；扫荡要求三星且体力不足回码正确；星数 bitmask 与重登一致；不做 `0x27E0`/`0x27F3` |
| 12 | 道馆与竞技核心（`dojang` / `arena`） | 道馆查询/挑战/购买/收益领取（`cs_battle_dojang_info/fight/buy/harvest` 4 条）；竞技场决斗（`cs_pvp_fight`：胜负结算、徽章/排名变化、次数扣减）、免费友谊切磋（`cs_pvp_free_fight`：45 级开放、不扣次数不改排名不发奖、`cs_pvp_get_free_fight_level`）、对手列表（`cs_pvp_get_list`）、前八名战报回放查询（2 条） | 决斗排名升降与次数重登保持；免费切磋确实零扣减；战报 `structDatas` 可回放。**道馆徽章殿堂 9 条不做** |
| 13 | 家园系统（`homeland`） | 家园基础信息（`cs_home_info`）、建筑建造/升级（`cs_home_build`）、家园任务/灵气操作（`cs_home_bounty_task_info`、`cs_home_cirrus_*`）、家园兑换（`cs_home_exchange`）；家园驻守/合成/加能量/日志/好友家园（`cs_homestead_*` 13 条）；家园 Boss（`cs_homeboss_*` 5 条） | 种植/建筑产出按时间戳结算；驻守精灵不重复占用；不可达独立按钮（如 `0x5145`）不放进自研面板 |
| 14 | 战斗引擎与回放编码（`pkqgo_battle`） | 支持 §3.2 与通过准入玩法所需的确定性结算与 `structDatas` 编码：普攻、主动技能、Buff/护盾/DoT/控制/复活等已验证效果族（覆盖 M46 已审计规则） | 固定 seed + 阵容 + 配表快照的战斗结果字节哈希恒定；最大回合与动作链上限生效 |
| 15 | 功能开关与面板入口控制（`feature_flags`） | 按功能模块配置开关；客户端主城/面板入口与启用模块一致；只有 §3.2 全部或 §3.3 准入通过的玩法才显示图标 | 关闭开关后服务端不注册该玩法路由、客户端不显示入口；任何面板点击后不得落到未实现桩 |

### 3.3 准入验证后开放清单（先过闭环测试，再决定是否做界面）

以下 7 组玩法服务端有成组实现的 handler，但存在已知的单服/单账号前置依赖或历史验收限制（例如组队/准备室房间初始化推送未实现、服务端公会等级上限受限、部分历史验收依赖注入面板进入等）。因此**不直接承诺可玩，而是先做无业务代码改动的闭环准入测试**（对应任务 `ADMIT-01`～`ADMIT-07`）：

| 验证任务 | 玩法组与已有协议规模 | 必须验证通过的完整链路 | 不通过时的处理 |
|---|---|---|---|
| `ADMIT-01` | 卡洛斯（`cs_carlos_*` 22 条） | 选场/报名或进入 → 移动/采矿/攻击 → 排行与聊天查询 → 重登战场与积分保留 | 默认 `feature_flags.karos = false` 不开放入口；服务端按 §3.2 已有 handler 保留或关闭 |
| `ADMIT-02` | 巨龙遗迹（`cs_carlos_relic_*` 15 条） | 进入岛屿 → 激活/挑战/占领/领奖 → 结算与奖励落库 → 重登状态一致 | 默认关闭入口，不伪造岛屿归属或奖励 |
| `ADMIT-03` | 公会基础与膜拜（`cs_family_*` 23 条 + 膜拜 2 条） | 单人建会 → 列表查询/成员管理 → 膜拜与膜拜战斗 → 重登成员与次数保持；明确公会等级不支持的升级/捐献子功能 | 只开放通过验证的子集入口；公会战、公会副本、等级≥2 专属功能一律不做 |
| `ADMIT-04` | 双打联赛已落地子集（7 条 + 双打阵容 3 条） | 不依赖未实现多人匹配房间 `0x520a` 的情况下完成报名/对战/结算/战报回放；若必须靠未实现房间才能推进则判不通过 | 判不通过则不开放双打联赛入口；阵容编辑仅作为只读个人配置功能验证后再单独评估 |
| `ADMIT-05` | 赏金玩法（`cs_bounty_*` 5 条） | 解锁/查询 → 挑战 → 领奖/购买次数 → 重启保留进度与次数 | 关闭入口，不写空 handler |
| `ADMIT-06` | 精灵特训（`cs_special_training_*` 5 条） | 查询 → 特训学习/刷新/战斗/领回奖励 → 重登精灵与奖励一致 | 关闭入口 |
| `ADMIT-07` | 事件挑战（`cs_nanm_*` 4 条与 Buff） | 开启事件 → Buff 选择/挑战战斗 → 结算与次数/状态保存 → 重登验证 | 关闭入口 |

准入测试必须使用**正常协议接口**驱动（测试可在准备阶段用数据库 fixture 预置角色等级/阵容，但业务推进本身不得调用 GM 后门或直接改库跳过状态机）。每项产出 `docs/admission/<name>.md` 结论：
- **结论通过**：该玩法并入 §3.2 范围，允许按五连 PR 模板提业务实现与客户端面板任务；
- **结论不通过**：该玩法并入 §3.4 不实现清单，入口永久隐藏（或由 `feature_flags` 默认关闭且不在首期开启）。

### 3.4 明确不实现清单（不建入口、不写业务逻辑、不编译空桩）

以下玩法和协议在任何情况下都不进入首期代码库与 UI（即使存在个别边角查询 handler，也不单独开放对应面板入口）：

| 类别 | 明确排除的玩法 / 协议（中文名 + 主要标识） | 排除原因 |
|---|---|---|
| 跨服战场与跨服赛事 | 卡拉狄加跨服战（`PM_GalacticaManager` 18 条）、征服之岛（`PM_ConquestManager` 19 条）、阿努比斯之门（`PM_AlubsManager` 28 条）、跨服公会战（`TK_UnionWarDataManager`）与跨服公会副本（`TK_UnionChapterData`）、跨服竞技场 type 817（`PM_WorldPVP8RanksManager` 11 条）、领域大师赛 type 815（`PM_PVP8RanksManager` 10 条）、联盟大赛/争霸（`PM_LeagueContestManager` 13 条）、至尊杯异星决赛（`PM_LastAlienWarDataManager` 7 条）、异星战场主玩法长尾（`PM_WorldKingInterface` 19 条）、冠军排位赛（`PM_WorldRankMatchManager` 18 条） | 依赖跨服分组/跨服赛季结算/大规模匹配状态，与单进程单世界定位冲突 |
| 多人组队、匹配房间与 3V3 | 3V3 积分赛（`PM_3v3MatchInterface`/`PM_3v3ReportUnit` 全部 10 条）、组队创建/邀请/审批/踢人/权限/队伍聊天长尾（`TK_GroupData` 余 9 条）、跨服/多人匹配准备室（`PM_MatchManager` 2 条，依赖未实现的 `0x520a` 房间初始化推送） | 单人单服无真实对手与房间来源；除非 `ADMIT-04` 在不依赖准备室条件下另行证明成立 |
| 状态与配表缺失的副本/地图玩法 | 新世界/迷宫 MMO（`PM_MMOCampaignManager` 5 条）、双子副本（`PM_TwinsManager` 14 条）、保卫营地（`Proto_campDefense` 9 条）、究极之洞迷宫（`Proto_maze` 10 条）、次元空间（`PM_DimensionSpaceManager` 10 条）、无尽之塔（`PM_EndlessTowerManager` 10 条）、极限挑战（`PM_ExtremeFightManager` 7 条）、挑战 Boss `cs_exboss_*` 扩展组（`PM_AdvBossMananger` 7 条）、无尽深渊 type 203（`TK_NodeHuaRong` 相关） | 服务端缺核心数值/地图事件/结算状态或已被取证冻结，不做残缺面板 |
| 符文/特殊竞技残余 | 符文争夺战 StoneWar 剩余 8 条与 StoneWar 面板（现有 `cs_stone_info` 仅查询不构成玩法，不开放 StoneWar 面板）、暗影竞技场（规则 10001 `cs_mirageRank_*` 12 条，当前无入口）、王者争霸（华丽大赛新实现 `PM_LayerKingRaceInterface` 未实现 7 条；旧实现 `PM_PerfectRaceInterface` `cs_race_*` 12 条为死代码直接忽略） | 部分仅有孤立查询包、部分客户端滚动/入口存在崩溃或零构造点，主循环均不成立 |
| 活动小游戏与运营长尾 | 农场大作战（`PM_FarmerBattleManager`）、迷雾探索（`PM_CrossFogManager`）、干饭王（`PM_EatKingManager`）、钓鱼大赛（`PM_FishingMatchManager`）、友谊比拼（`PM_FriendshipCompetitionManager`）、神兽突破/放生（`PM_GodSpBreakUpManager`）、技巧大师赛/黄金矿工（`PM_GoldenMinerManager`）、修行之地（`PM_PracticelandManager`）、消消乐（`PM_PuzzleManager`）、主题 Boss/王者 Boss（`PM_ThemeBossManager` 主体 14 条；折扣券查询不单做面板）、世界地图/异兽入侵（`PM_ZoomMapManager` 9 请求 + 3 推送） | 不属于最小核心养成闭环，配表与活动规则/奖励表缺失或成本远超核心范围 |
| 死协议、命令冲突与不可达入口 | `cs_item_compound 0x2987`、`cs_item_use_info 0x298d`、`cs_alphaGer_level_up 0x48b5`、`cs_ger_set_body 0x28f6`（与皮肤命令号冲突且无自身调用）、魂装融合/洗练/重铸/萃取 7 条（`0x60e1`..`0x60ef`）、登录页演示战 `cs_account_demo 0x2722`、冒险完美奖励 `cs_battle_perfect_reward 0x27E0`、冒险 Boss 奖励信息 `0x27F3`；道馆徽章殿堂（`PM_MapHallsManager` 9 条）；原客户端不可达坏入口（`0x5145`、联系 GM `110` 面板按钮等）；`0x4D61` 无计数来源的 21 类任务进度推送类型（type 2/4/5/6/7/8/11/12/13/16/18/19/20 等已冻结项） | 零调用点、命令号冲突、应答被客户端忽略、缺入口/配表或原客户端自身硬编码阻塞；自研客户端不重造坏按钮 |
| 商业化与平台壳 SDK | 渠道聚合登录 SDK（QuickSDK 等）、微信/支付宝原生支付、应用内充值购买、广告 SDK、网页运营商城、原 APK 加固壳与重打包、Frida 注入与 SO 在线补丁 | 与自有代码和单服自建定位无关；一期无真实货币交易 |

### 3.5 首期界面闭包盘点（客户端开工前置检查）

在批量开发客户端面板前，用脚本基于 **§3.2 功能入口 + 已通过准入验证的入口** 计算界面闭包并输出 `FEATURE_UI_CLOSURE.json`：

- 根 CCB、递归子 CCB（`CCBFile`）、Spine（`.skel`/`.json`/`.atlas`）、图集（`.plist`）与纹理、配表、请求/应答/推送命令号清单；
- **反向校验**：闭包中引用的每个请求命令号必须属于“§3.2 服务端实现清单”或“已通过准入模块的命令集”，发现引用了 §3.4 排除命令时直接报错；
- 面板复杂度三档统计：S（简单绑定）/ M（列表与多标签）/ L（自绘交互，如拖拽摆阵、特殊棋盘）。被识别为 L 或依赖未实现协议的面板不自动排入开发批次，需单独提任务评审。

## 4. 目标技术栈与架构决策（已评审基线）

| 域 | 决策 | 关键约束 |
|---|---|---|
| 服务端语言/构建 | **C++20**，CMake ≥ 3.24 + Ninja + `CMakePresets.json` | 遵循 Google C++ Style（80 列、2 空格、`.h`/`.cc`）；新工程文件名小写下划线 |
| 网络与 HTTP/WS | **Boost.Asio + Boost.Beast**（header-only 用法，锁 SHA-256） | HTTP/WS 同端口，WS 用 RFC 6455 标准库实现（不自写 SHA-1/分片状态机）；可选 legacy TCP 端口；TLS 生产由反代终结，内置 SSL 为可选编译项 |
| 外围 JSON / 配置 | **nlohmann/json**（`allow_exceptions=false`）/ **toml++** | JSON 只用于 HTTP 登录/配置/管理接口，游戏内业务帧不用 JSON |
| 存储 | **SQLite3（WAL）+ 薄 RAII 封装** | 编译 `SQLITE_DQS=0`；同步事务写穿；**按模块独立版本表迁移**（见 FR-030） |
| 密码与加密 | **libsodium** | Argon2id 密码哈希、CSPRNG、SHA-256/HMAC；客户端零解密 |
| 日志 | **spdlog**（同步文件轮转 + stdout） | 敏感字段脱敏；单行结构化可 grep |
| 服务端并发 | **Asio IO 线程池（2～4）+ 单逻辑线程事件循环** | 非固定 20 TPS 空转；最小堆定时器 + 读时懒结算；每会话 `asio::strand` 写出 |
| 服务端可插拔 | **独立 CMake 静态库模块 + 显式 manifest + feature flag** | 禁 `dlopen` C++ ABI 插件；一期不引 Lua；模块表版本独立迁移 |
| 配表热更 | **`std::shared_ptr<const TableSnapshot>` 原子替换** | 后台构建并全量校验，成功后无锁切换；失败保留旧快照 |
| 客户端引擎 | **Cocos Creator 3.8 LTS + TypeScript strict** | pnpm workspace；`wire`/`protocol`/`core` 纯 TS 零 `cc` 依赖 |
| 骨骼与 UI 资产 | **Spine 3.8**（已核实原库版本为 3.8）+ **CCB v5 离线转 `ui.json` IR** | 自定义 `CcbTimelinePlayer` 与 `SpineWidget`（含 Slot 挂点/混合/裁剪支持） |
| 通信协议 | **原版大端二进制线格式 + WSS 承载** | C→S `[u16 BE len][u8 flag][u16 cmd]`，S→C `[u32 BE len][u8 kind][u16 cmd]`；1 WS 二进制消息 = 1 完整逻辑帧；登录外围 HTTPS/WSS 票据 |
| 客户端可插拔 | **`FeatureModule` 契约 + 路由贡献表 + AssetScope** | 代码静态/平台分包，禁远程 eval JS；资源远程 AssetBundle |

---

## 5. 功能需求（Functional Requirements）

> 编号为后续 `TASKS.md` 任务追溯的唯一需求编号。所有条目均为“必须（MUST）”除非标为“应该（SHOULD）”。

### FR-001 范围闭包与功能开关

- 提供离线脚本根据 §3.5 的已开放功能入口表生成首期界面闭包报告（`FEATURE_UI_CLOSURE.json`），列出每个根面板的复杂度分级、全部依赖资产，并反向校验不引用 §3.4 排除命令。
- 服务端支持配置文件 `feature_flags`（模块 ID → bool），未启用模块不注册其命令 handler，并对客户端下发模块启用状态或隐藏对应入口；客户端 `FeatureRegistry` 只装配启用的模块。
- 模块启用状态在启动时写入结构化日志（`module_id, enabled, registered_cmds`），便于 Review 和排障。

### FR-002 工程构建与代码质量基线

- 新 C++ 工程独立目录构建：CMake ≥ 3.24 + Ninja + `CMakePresets.json`（至少含 `debug`、`release`、`asan` 三个 preset），导出 `compile_commands.json`，C++20 标准，第三方依赖通过 CMake FetchContent 固定版本与 SHA-256。
- Google C++ 规范机器化：仓库内提供 80 列、2 空格缩进的 `.clang-format` 和 `.clang-tidy`；CI 对改动的 `.h`/`.cc` 强制 `clang-format --dry-run --Werror` 与配置内的 `clang-tidy` 检查。
- CI 静态边界门禁：自动扫描 C++ 跨玩法模块私有 `#include`、客户端跨 `features` 私有 `import` 和纯逻辑包对 `cc` 的 import；发现违规即阻断合入。
- CI PR 规模门禁：自动统计 PR 中手写非测试生产代码改动行数（排除生成目录与 lock 文件），超过硬上限 600 行即失败并提示拆任务。
- 基线测试入口统一：提供一条命令（脚本或 Make/CMake target）同时运行 C++ `ctest`、Python 黑盒测试与客户端 TS 单元测试，返回非 0 即代表基线未过。

### FR-010 网络传输

- 使用 Boost.Asio + Beast 实现非阻塞 TCP 连接管理；HTTP 与 WebSocket 升级在同一端口完成（`/ws` 或配置路径升级 WS，其余路径交给 HTTP JSON 路由）。
- WebSocket 消息规则：**1 个 Binary Message 恰好包含 1 个完整逻辑帧**；收到文本帧、超限帧（默认上限如 256 KB，可按协议实测配置）、残缺或非法 opcode 时按 RFC 6455 关闭连接并记录原因。
- 可选 legacy TCP 端口：流式缓冲拆包支持半包/粘包（依据各自方向的 BE 长度字段拆包），与 WS 走同一个会话入口 `OnLogicalFrame(span)`。
- 每会话具备连接级 `epoch`（单调递增）与心跳超时检测；超过超时未收到任何业务帧或心跳回复则关闭会话并清理在线映射。
- 每会话有界发送队列（帧数与字节数双上限）：慢客户端可合并/丢弃非关键推送，关键队列溢出时主动断开并打日志；防止单慢连接耗尽服务端内存。
- 支持优雅停机：停止接收新连接 → 在途逻辑处理完成（限时）→ 关闭会话 → 数据库 WAL checkpoint → 退出码 0。收到 SIGKILL 时保证已提交事务不丢失。

### FR-020 二进制协议与路由

- 提供 `ByteReader`（基于 `std::span<const std::byte>` 零拷贝只读）与 `ByteWriter`（写入 `std::vector<std::byte>`）：
  - 支持大端 `u8/u16/u32/u64`、16 字节 `u128`（`fightPower` 等需要）、`[u16 BE len]` UTF-8 字符串、`PreRead`/`Peek` 预读、`Skip`；
  - 粘性错误状态 `ok()`：任何越界后停止消费并置错；所有变长数组读取先检查 `count` 相对剩余字节的最小记录字节数和业务硬上限。
- 帧编解码严格区分双向头：C→S 5 字节头 `[u16 total][u8 flag][u16 cmd]`；S→C 7 字节头 `[u32 total][u8 kind][u16 cmd]`（含 `kind == 1` 的 zlib 分支预留或明确拒绝策略——一期明确支持 `kind == 0` 明文，非 0 明确记录并拒绝）。
- `CommandRouter` 按 `cmd` 分发到类型化 handler：重复注册同一请求 cmd 在启动期直接报错；推送 cmd 按模块 `manifest` 记录归属；非 `+1` 应答显式写在路由/编解码定义中，不允许隐式默认 `+1` 掩盖特例。
- **不写全零空桩**：未实现/未启用的命令不进入路由表；收到未注册命令时按产品策略**静默丢弃（或明确回固定错误码，需与客户端约定一致）并计入 `unhandled_cmd_total` 指标**，绝不回伪造成功包。
- 为帧解码器与核心 `ByteReader` 提供 libFuzzer 目标与初始 seed corpus，纳入 CI/定时任务。

### FR-030 持久化与事务一致性

- SQLite 运行参数：`journal_mode=WAL`、`foreign_keys=ON`、`busy_timeout=5000`，编译开启 `SQLITE_DQS=0`。薄 RAII 封装 `DbConnection` / `Statement` / `Transaction`，不引入 ORM。
- **模块独立 Schema 版本**：不使用全局 `PRAGMA user_version` 承载所有玩法迁移（避免后插模块抢版本号）。改为一张公共表 `module_schema_version(module TEXT PRIMARY KEY, version INTEGER NOT NULL)`，每个模块声明自己的 `v1 -> v2 ...` 迁移函数数组；启动时逐模块在事务内按序迁移，迁移函数重名/版本跳号/模块名重复在启动测试中直接失败。高版本数据库遇到低版本二进制时拒绝启动（前向只进不退）。
- **事务一致性铁律**：玩法写操作在逻辑线程内开启 `Transaction`，先在事务内写入 SQL 并更新本次命令的 `ChangeSet`/Outbox 列表；`COMMIT` 成功后才应用到内存实时对象（或将变更按写穿顺序应用并保证失败回滚）并将 Outbox 帧投递发送。任何路径都不允许在 commit 前把成功推送发给客户端。
- **拒绝整份 Role 深拷贝回滚**：每次命令只构造本次涉及实体的变更集或事务失败时按脏主键从库重载，避免每次点击深拷贝整个大对象。
- 提供在线备份接口（调用 SQLite `VACUUM INTO` 到指定目录，生成带时间戳的新文件，不覆盖现有文件）与定期 WAL checkpoint。

### FR-040 账号、鉴权与安全会话

- 自有账号模型：邮箱（规范化 trim + 小写）+ 密码（长度 8～128 字节，libsodium Argon2id 哈希存储）。支持配置开关控制是否开放公开注册；支持离线运营 CLI 直接创建/重置账号作为自建服初始化手段。
- 邮箱验证码流程（如启用注册验证或找回密码）通过 SMTP 发送；未配置 SMTP 时明确返回“邮件服务不可用”，**不生成明文假验证码进日志**。开发环境可配置本地 SMTP 抓包工具联调。
- 登录成功签发短期/有限期随机 bearer token（CSPRNG 生成 ≥ 32 字节）；服务端只存 token 的 SHA-256 摘要，支持固定过期时间（默认 30 天）、resume 旋转 token（保持原截止时间）、心跳（不延长 token 寿命）、登出吊销。
- 安全与防护：
  - 单账号同一时刻最多一个在线游戏 socket，新连接登录/resume 成功时踢掉旧连接并发送明确 kick 原因码；
  - 登录/注册/找回密码/resume 按 IP 与账号维度做内存滑动窗口限流；未知邮箱也执行一次伪 Argon2 校验以抹平时间侧信道；
  - 密码、完整 token、邮箱验证码绝不写入日志；审计日志只记事件类型、结果、账号 UUID 和必要原因码。
- WSS 会话认证：HTTP 登录签发一次性/短期会话 ticket（或账号 token 直接在 WS 首帧提交，二选一并写入接口文档），验证后绑定角色会话；认证失败在限定次数内关闭连接。

### FR-050 配表离线管线与原子热更

- 离线工具负责：解 `.xb`（半字节互换 + `^0x1A`）、识别 UTF-8/GBK 并统一转 UTF-8、解析 XML/TSV、按每表 Schema 做字段类型/必填/数值范围/跨表引用校验。
- 离线产物为干净 UTF-8 TSV（或紧凑 JSON）+ C++ 强类型 Row 结构体与生成加载代码。C++ 运行时**不执行 `.xb` 解密、不解析 GBK、不依赖 Python**。
- `TableRegistry` 持有 `std::shared_ptr<const TableSnapshot>`：启动加载失败即拒绝启动；热更时后台构建完整快照并跑跨表引用校验，全部通过后原子替换，任何读取线程持旧快照安全读完；校验失败保留旧表并输出具体表名、行号、字段错误。

### FR-060 服务端核心玩法模块

所有玩法模块遵循统一内部目录与边界（`schema`、`repository`、`model`、`codec`、`service`、`handler`、`module`），并满足：

- 真实状态与持久化：有状态变更的模块必须有 SQLite 表或归属核心实体的明确列，禁止只存内存重启即丢；
- 模块开关：可通过 `feature_flags` 独立禁用；禁用后不注册路由、不订阅领域事件、不注册定时器；
- 每个模块都提供 GoogleTest 规则测试与 Python 黑盒测试（正常流程、边界拒绝、非法包长、并发/重复请求幂等或拒绝、重启保留、涉及货币/道具消耗的 SIGKILL 保留）。

各核心模块需求与 §3.2 的 15 个功能域一一对应（子任务见 `TASKS.md`），补充以下跨模块约束：

| 模块族 | 核心不变式 / 验收重点 |
|---|---|
| `role` / `lineup` / `ger` | 区服唯一角色；核心阵容 `TK_TeamData` 的 `standup/unload/move_pos` 与标签快照（`PM_NewTeamManager`）分开建模，不混淆两套命令；材料精灵校验后原子扣除；进化/换型后旧 UID 在编队与装备中的引用同事务更新 |
| `bag` / `equip` | Type-105 按独立份行存储不合并丢 UID；槽位与穿戴归属唯一；洗练临时属性确认前不覆盖正式属性；冻结命令（`0x2987`、`0x48b5` 等）不进路由表 |
| `trainer` / `pet_raise` | 时间相关结算全部通过可注入时钟接口；宠物进化/随机属性使用服务端 PRNG 并可回放复现 |
| `shop` / `gacha` / `sign` | 限购与签到次数持久化；抽卡随机流与抽取次数绑定可测；非付费闭环的充值占位入口不开放 |
| `mail` / `friend` / `chat` / `rank` | 附件领取与入包同事务；好友互赠体力有日上限；榜单查询分页稳定且只读 |
| `task` / `pokedex` / `handbook` / `medal` | 任务与成就共用 `cs_task_get_info` / `cs_task_operate` 协议，进度更新由领域事件驱动；未建模条件诚实返回未达标值 |
| `dungeon` / `dojang` / `arena` | 三星扫荡（`0x27E6`）与普通挑战/重置分开测试；道馆徽章 `PM_MapHallsManager` 与道馆战斗 `PM_DojangManager` 严格区分；免费友谊切磋不改排名不扣次数 |
| `homeland` | 家园基础（`PM_HomeLandManager`）、家园种植/驻守（`PM_HomeLandInterface`）与家园 Boss 各自独立持久化；不可达死按钮不生成 |

### FR-070 战斗引擎与回放编码

- 战斗引擎编译为独立静态库 `pkqgo_battle`：CMake 层面不链接 `net`、`storage`，不读写 socket 和数据库。
- 纯函数式入口：`BattleResult RunBattle(const BattleInput& input, const TableView& tables)`。
- 确定性：显式 `seed` 派生的固定 PRNG（如 PCG32 / `mt19937_64` 封装），禁 `rand()`；同速出手用稳定键排序（速度降序、站位升序）；伤害/暴击/减伤用整数基点（`10000 = 100%`）计算。
- 有界执行：强制最大回合数与最大动作触发链深度，超限按明确规则结算，杜绝技能互触死循环。
- 引擎输出领域 `BattleEvent` 列表与胜负/奖励摘要；独立 `fight_codec` 模块将其编码为原版 `sc_fight_request` / `structDatas` 线格式，支持战报持久化与回放查询。
- 建立 Golden Replay 基准集（固定阵容 + 配表版本 + seed → 固定事件流哈希/字节流），引擎重构时零意外漂移。

### FR-080 离线资源与 CCB 转换管线

- **纹理与图集**：`.pvr.ccz`（`CCZ!` + zlib + 未压缩 PVR v2 RGBA4444/RGBA8888）离线解码为无损 PNG；`.plist` 完整保留 `textureRotated`、裁剪 `spriteOffset` 与 `spriteSourceSize`（防 CCB 坐标错位）。
- **CCB v5 解析**：实现标准 v5 头（魔数 `0x63636269`、版本 5、JavaScriptControlled flag）、位压缩整数 `readInt` 与 `alignBits`、字符串缓存、节点树、属性类型、时间轴/关键帧（含回调与音效关键帧）解析。
- **自定义扩展支持**：覆盖原作自定义 Loader/属性/动作（至少含 `CCSpineLoader` 的 Spine 属性、`CCBSetSpineAction`、`CCBSetSpineLoop`、`CCBSetParticleActive`、`CCBSetSpriteFrame`、`CCBSetZorder`、`CCBSoundEffect`、`CCBFile` 子文件、成员变量 `m_*` 绑定、按钮/回调 selector）。
- **显式失败，不静默吞错**：遇到未实现的 prop type、未知节点类或解析后字节剩余量不为预期时，离线工具报错并输出 `文件路径 + 字节偏移 + 字段名`；只有列入白名单的非核心缺失装饰资产才允许显式降级占位并写入报告。
- **闭包与产物**：构建每个玩法的 `ui.json`（含节点树、anchor/position/scale/zorder、九宫格 insets、字体/纹理逻辑 key、Spine key、`member_refs` 映射、时间轴轨道、回调 action 名）与全局 `asset-manifest.json`（逻辑 key → 文件 hash/大小/所属 Bundle）。共享纹理/字体只进 `common` Bundle 不重复打包。

### FR-090 客户端协议与状态内核

- `wire`、`protocol`、`core` 包**零 `cc` import**，可在 Node 直接运行。
- `wire` 实现与 C++ 相同规则的 `ByteReader`/`ByteWriter`（大端、`u128` 精确表示、粘性错误或抛出内部受控异常——TS 侧约定为统一 `DecodeError` 捕获）、请求/应答帧拆包与组包；配与 C++ 完全相同的 Golden hex 测试文件双端对拍。
- 传输接口抽象 `SocketLike`（浏览器原生 `WebSocket` 与微信 `wx.connectSocket` 各自实现适配器），支持连接状态机、心跳、指数退避重连（带随机抖动与最大间隔）、`epoch` 代次丢弃旧包。
- **Push-first 分发**：入站帧先按推送处理器表派发更新 `CoreStores`，再匹配 RPC pending 请求；pending 请求关联使用显式 `replyCmd`（默认 `cmd+1` 仅作注册时声明值）与按 cmd 串行队列；支持 `AbortSignal`（面板关闭自动取消回调）与超时。
- `CoreStores` 统一管理角色摘要、背包道具、精灵列表、货币等跨玩法真源数据，提供类型化只读订阅接口；玩法模块不得私自缓存一份权威背包再本地扣减。

### FR-100 客户端 UI 运行时

- **`CcbViewFactory`**：按 `ui.json` 实例化 Creator 节点树，保持原版竖屏 `640 × 1222.5`（以具体 CCB 根设计尺寸为准）、左下原点、anchor/position/scale/rotation/zorder、九宫格 insets、ProgressTimer、BMFont/数字字体。生成强类型 `Refs` 映射，控制器通过成员引用访问节点而非到处 `getChildByName`。
- **`CcbTimelinePlayer`**：自研轻量时间轴播放器（在 `update(dt)` 驱动），支持位移/缩放/旋转/透明度/可见性/切帧插值与缓动，支持自定义关键帧回调（Spine 动作/循环、粒子开关、音效、zorder、回调函数名）与多动画序列切换、循环和完成回调。
- **`SpineWidget`**：基于 Creator Spine 3.8 封装 `setAnimation`/`addAnimation`/`setSkin`/循环/完成事件；支持 `SpineSlotBinder`（在 `lateUpdate` 将 UI 节点按指定 slot 骨骼世界坐标/旋转同步到父节点坐标系）；PoC 验证双色染色、裁剪附件和预乘 alpha 混合表现。
- **`VirtualList`**：支持复用节点池、滚动方向、可变行高、点击与长按/选中态，支撑背包、邮件、好友、排行等百级/千级行数据，禁止一次性创建全部行节点。
- **`UIManager`**：场景（Login / Town / Battle）与窗口分层带（HUD / Window / Modal / Guide / Toast）；同 `panelId` 单例与多例策略；异步加载期间可取消（关闭不再弹出）、双击防重入；返回键/返回动作统一关最上层可关闭窗口；窗口 `dispose` 自动释放事件订阅、定时器与 `AssetScope`。

### FR-110 客户端可插拔玩法框架与模块

- 每个玩法实现 `FeatureModule` 契约：`id`、`manifest`（`functionType`、路由表 `routes`、推送归属 `pushCmds`、依赖 Bundle 列表 `bundles`）、`setup(ctx)`；可选清理钩子由 `ctx` 生命周期对象自动回收。
- 模块只通过 `FeatureContext` 窄接口访问能力（类型化请求 `net`、只读 Store 订阅、路由 `ui/router`、`tables`、`assets: AssetScope`、类型化 `bus`）；模块目录间禁止直接 import 内部实现文件（ESLint `no-restricted-imports` 强制）。
- 实现 `NavigationRouter`（承接原版 `taskFunctionJump` 类需求：任务/红点/入口跳转到指定玩法深层页面并携带参数），跳转前检查模块是否启用、路由是否存在、参数 schema 是否合法。
- 资源加载按模块 AssetBundle 组织；每个面板或战斗持有一个 `AssetScope`，关闭释放计数；底层纹理/SkeletonData 进入可配置的空闲延迟 LRU 缓存（默认 30～60 秒）防止来回切换抖动重载。
- 客户端面板严格按 §3.2 清单与 §3.5 界面闭包结果逐批实现，优先顺序：登录/区服/建角 → 主城与角色顶栏 → 精灵/核心阵容上下阵 → 背包/普通装备 → 副本挑战与战斗回放 → 商店/扭蛋 → 邮件/签到/任务成就/图鉴 → 道馆/竞技场 → 其他 §3.2 装备与养成扩展子系统；§3.3 玩法只在准入通过后追加。

### FR-120 三端发布与平台适配

- **Web**：构建静态资源由 HTTPS 静态服务器或反代托管；支持 WSS；竖屏居中 letterbox 显示，两侧填充背景或纯色，安全区留白；切后台暂停表现层动画与音效、回前台用服务端时间校准倒计时；首次触摸解锁音频。
- **原生 APK**：Cocos Creator 原生构建 arm64 APK；仅 `INTERNET` / `ACCESS_NETWORK_STATE` 权限；自有包名/签名；首包只带启动与 `common` 资源，其余玩法资源从配置的私有资源服务下载并校验 SHA-256 后落盘缓存（LAN 开发支持 debug 变体明文 HTTP，release 强制 HTTPS）；Android 物理返回键接入 `UIManager` 返回栈；切后台/回前台恢复会话心跳。
- **微信小游戏**：Cocos Creator 导出微信小游戏；主包控制在微信当期主包上限内（目标 ≤ 3.5MB），玩法代码走分包（subpackage）、美术/骨骼/配表走远程 AssetBundle + 本地文件缓存；`PlatformAdapter` 封装 `wx.connectSocket`、`wx.setStorageSync`、生命周期 `onShow/onHide`、网络状态；正式环境使用已备案且配置进白名单的 HTTPS/WSS 域名。代码绝不通过远端下载 eval 执行。

### FR-130 可观测性与管理后台

- 服务端结构化日志包含 `trace/session id`、`cmd`（hex）、方向、耗时、结果码；密码/token 等字段由日志过滤器统一打码。
- 客户端维护最近 100 帧的内存环形诊断缓冲（方向、cmd、长度、截断 hex，登录帧脱敏），出错时可一键导出文本报告。
- 模块级异常隔离：单个客户端面板回调抛异常时捕获、上报并关闭该异常面板，不中断游戏主循环；服务端单个 handler 异常（若第三方层捕获到）不导致整个逻辑线程退出（仅作兜底防御，正常逻辑错误仍用错误码返回）。
- 服务端管理 HTTP 端口（默认只绑 `127.0.0.1` 或独立管理 Bearer token）：`/healthz`、`/metrics`（Prometheus 文本）、`/backup`、`/modules`（已加载模块与开关）、带完整审计日志的受保护 GM 接口（发道具/邮件、查角色）。

### FR-140 测试、对照验收与旧链退役

- 每个 PR 必须先跑相关基线测试确认起点绿、改完再跑一遍全绿后才提交（写进任务验收模板）。
- 无头 TS 客户端机器人（复用线上 `wire/protocol/core`）能直接对真实服务端跑完整 A 核心闭环，纳入 CI。
- Web 端用 Playwright 做关键路径 E2E；对照原版 arm64 截图做布局区域对比（屏蔽动态数值/时间/随机战斗伤害）。
- 三端冒烟矩阵：Chrome + Safari（或 WebKit）、中低端 Android 真机、微信开发者工具 + iOS 与 Android 微信真机；覆盖弱网延迟、断线重连、服务端重启、切后台 5 分钟恢复、连续快速点击按钮。
- 运行时纯净性：代码库与运行包从第一天起就不包含 Frida 注入脚本、`.so` 补丁或反编译代码文件。每通过一个自研客户端切片，在验收记录中标记该模块不再依赖原客户端补丁环境验收。

---

## 6. 非功能需求（Non-Functional Requirements）

| 编号 | 类别 | 指标与要求 |
|---|---|---|
| NFR-01 | 服务端性能 | 目标规模 **100 CCU**（单进程单世界）；常规业务请求纯服务端处理 p95 < 20ms（不含网络传输）；单场核心回合战斗纯结算目标 < 5ms（以基线压测结果校准）；配置热更原子切换不阻塞逻辑线程读表 |
| NFR-02 | 资源与内存预算 | 服务端常驻内存（含公共表快照）目标 < 1 GB；客户端主城常态目标 draw calls < 60；微信小游戏 iOS 真机连续开关 50 个面板/进出 10 次战斗无 OOM 闪退、无纹理单调上涨不回落 |
| NFR-03 | 包体预算 | APK 安装包首包目标 ≤ 100 MB（美术资源主要走远程 Bundle 按需下载）；小游戏主包目标 ≤ 3.5 MB（且不超微信当期硬上限）；本地远程资源缓存默认上限 300 MB，支持 LRU 淘汰 |
| NFR-04 | 安全 | 密码 Argon2id、token 只存摘要、全链路 TLS（生产）、限流防爆破、日志零明文凭证；协议解析 ASan/UBSan 零报告、libFuzzer 无崩溃、畸形包不造成死循环/无界内存分配 |
| NFR-05 | 可靠性 | 已提交事务 SIGKILL 后 100% 保留；进程启动发现 DB 版本高于二进制拒绝启动；单模块异常不扩散到无关模块；重连后旧 epoch 数据零串扰 |
| NFR-06 | 可评审性（硬红线） | 单个 PR 手写生产代码目标 ≤ 400 行、硬上限 600 行（自动生成代码/测试单独提交并说明）；单文件非生成代码目标 ≤ 600 行，超过 1,000 行必须有拆分计划；函数目标 ≤ 30 行、>40 行审视拆分、≤80 行硬上限；嵌套 ≤ 4 层 |
| NFR-07 | 代码规范 | C++ 100% 通过 Google 风格 `.clang-format`（80 列、2 空格、include guard、`.h`/`.cc`）与配置的 `clang-tidy` 检查；代码/注释/commit 信息全英文；Commit 遵循 Conventional Commits（一行标题 + 空行 + `-` 英文正文列表） |
| NFR-08 | 可复现构建 | CMake FetchContent 固定版本与 SHA-256；离线环境可复用 `_deps` 或指定 `FETCHCONTENT_SOURCE_DIR_*` 构建；资源管线相同输入输出 manifest hash 完全一致（文件列表排序确定性） |

---

## 7. 代码规范与工程约束摘要

完整规范见 [CODING_STANDARDS.md](./CODING_STANDARDS.md)，其中以下条款为一票否决项：

1. C++ 遵循 Google C++ Style Guide：文件 `.h`/`.cc` 小写下划线、include guard（不用 `#pragma once`）、2 空格缩进、80 列、PascalCase 类型与常规函数、`snake_case` 变量、`snake_case_` 类成员、`kCamelCase` 常量、`enum class`。
2. 禁止裸 `new/delete`、禁 C 风格强转、`nullptr` 替代 `NULL`；优先 `std::unique_ptr` 与按值返回。
3. **禁止主动 `throw` 业务异常**：跨模块用 `Status` / `Result<T>` / 粘性 `ByteReader` 返回错误；第三方库只在 `net/` 等边界做窄范围异常捕获转错误码。
4. 头文件禁止 `using namespace`；输入参数在前、输出参数在后；单参数构造函数与转换运算符 `explicit`；虚方法写 `override`/`final`；基类虚析构。
5. `string_view`/`span` 不跨生命周期保存；Asio 异步回调禁止 `[&]` 捕获，必须显式捕获 `self`/弱引用并在会话 strand 上执行。
6. 模块边界：C++ 玩法模块互不 include 内部头，`battle`/`domain` 不碰 IO/DB；客户端玩法目录互不 import 内部文件，纯逻辑包不 import `cc`。

---

## 8. 评审机制：如何保证每个模块“可控”

为保证模块实现可控、评审高效，工程流程执行以下规则（对应操作细节见 `TASKS.md`）：

1. **接口先行（Interface-First）**：新模块或跨模块公共接口先提一个只改 `.h` 头文件（或 TS 接口文件）与测试用例清单的小 PR（建议 ≤ 150 行）。Reviewer 确认职责、输入输出和错误模型后再写 `.cc` 实现。
2. **目录白名单**：每个任务在开工前声明“允许修改的目录/文件列表”。PR 中出现白名单外的文件改动，默认打回（唯一的公共集成点如 `manifest.cc` 增一行需在任务卡中预先写明）。
3. **固定五连拆分模板**：每个服务端/客户端领域模块拆成 **Schema/Repo → 纯领域逻辑 → Wire Codec → Handler/装配 → 黑盒与故障注入** 五个独立 PR，不混在一起提。
4. **规模门禁**：CI 脚本检查 PR 手写非测试代码增删行数（排除 lock 文件和明确的生成目录），超过硬上限 600 行即失败，必须在合入前拆小。
5. **测试先行于合入**：每个实现 PR 必须同时包含对应单测；黑盒验收 PR 必须能证明“把新功能关掉/换成错误实现时测试确实会失败”（防假测试、防空断言）。
6. **独立可回滚**：每个 PR 合入后主干测试仍然全绿，且该模块可通过 feature flag 关闭，绝不产生“半个功能只能靠后续 3 个 PR 才能用”的中间态。

---

## 9. 里程碑与准出标准

| 里程碑 | 目标 | 准出标准（Demo 可见 + 测试可证） |
|---|---|---|
| **M0 范围与契约冻结** | 首期界面闭包清单产出与反向协议校验；编码规范与 CI 门禁就绪 | 闭包报告评审冻结；空工程在 Web/APK/小游戏三端各跑通一个启动页；CI 门禁生效 |
| **M1 C++ 网络与协议底座** | WSS/HTTP/legacy TCP、ByteReader/Writer、Router、SQLite RAII、独立模块迁移器、Outbox 可用 | 畸形包 fuzzer 无 crash；SIGKILL 不丢已提交事务测试通过；ASan/UBSan 全绿 |
| **M2 新号主链路垂直切片** | 自有账号登录/恢复 + 区服/建角 + 主城竖屏还原 + 背包查看 + 副本一场战斗回放与结算 + 重登保留 | Web/APK/小游戏三端手动走通；无头机器人 E2E 自动通过；原版 arm64 对照截图通过 |
| **M3 核心养成与经济闭环** | 精灵升级/升星、装备核心、编队、商店/扭蛋、邮件、任务/日常、图鉴、扫荡/星箱等模块按五连 PR 落地 | 核心持久化与协议断言全绿；开放入口零空桩；对应核心面板通过自研客户端独立验收 |
| **M4 战斗补全与范围冻结** | 战斗技能效果按族补齐至首期功能需要；完成 §3.3 七组玩法的准入验证 | Golden Replay 与服务端对拍通过；准入结论落盘，未通过的玩法入口全部保持关闭 |
| **M5 三端发布加固与发布冻结** | 性能/内存压测达标、资源缓存与热更稳定、无残留未实现桩 | 三端冒烟矩阵与 50 次面板压力测试通过；首期功能验收记录完整；代码规范 100% 达标 |

---

## 10. 风险与对策（产品级）

| 风险 | 对策 |
|---|---|
| 面板闭包过大导致客户端工期失控 | M0 强制闭包统计并按 S/M/L 分级；严格冻结非 A 范围；优先打通主流程闭环再扩长尾 |
| CCB 自定义属性遗漏或 Spine 3.8 表现细节不一致 | 转换器遇未知 prop 直接报错并带偏移；P1 PoC 先用登录、顶栏、复杂精灵面板三类极限样本压测三端 |
| 协议字段线序推断错误 | 不信任自动提取的扁平 `Read*` 列表；所有消息配真实抓包/测试字节的 Golden Hex；C++ 与 TS 共用同一份测试向量对拍 |
| 小游戏内存/包体超限 | 首包最小化、分包代码、远端 Bundle 按需下载与 LRU 释放；M2 早期就上 iOS 微信真机压测，不拖到最后 |
| 模块“可插拔”被写成全局单例互调 | 窄 `FeatureContext` 接口、事件订阅按模块生命周期自动解绑、CI 静态依赖边界检查 |
| PR 越写越大、Reviewer 看不懂 | CI 硬卡行数上限 + 目录白名单 + 接口先行 PR + 五连模板，超限拆任务不特批放水 |

---

## 11. 产品边界决策（已固化）

| 编号 | 决策项 | 决策结论 |
|---|---|---|
| D1 | 协议基线 | 业务帧兼容原版大端二进制协议与既有线序；账号外围认证走 HTTPS/WSS 票据，不使用自定义重排命令号 |
| D2 | 第三端形态 | 游戏本体采用**微信小游戏**（Canvas/WebGL）；传统 WXML 小程序不承载游戏主界面，未来如需仅做外围查询或 `web-view` 入口 |
| D3 | 画面方向基线 | 还原基线锁死原版竖屏设计坐标（`640 × 1222.5` 设计空间），宽屏只做等比缩放、letterbox 与安全区留白；横屏重排属于 A 冻结后的可选增强 |
| D4 | 账号注册默认策略 | `allow_open_registration` 默认 `true`，支持邮箱+密码直接注册；邮件验证码开关默认关闭，配置 SMTP 后可开启；同时提供管理员 CLI 建号能力，无 SMTP 也能正常运行核心玩法 |
| D5 | 竞技与排行口径 | 竞技场与排行采用异步镜像/机器人对手，不做实时同屏 PVP，与单进程单世界、100 CCU 目标架构一致 |
