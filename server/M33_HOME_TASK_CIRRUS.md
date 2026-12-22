# M33 家园收尾（PM_HomeLandManager 剩余 7 条，schema v51）

> 状态：**协议级 + 持久化断言已完成并提交**；7 条命令均为相邻 +1，`frame.hpp`
> 无需新增映射，`protocol.yaml` 已有对应条目（未改）。arm64 原 UI：家园任务大厅 /
> 悬赏 / 魔藤战斗、生产、领奖 / 积分兑换与 `0x514D` 状态机流程已通过；
> `cs_home_up_stage 0x5145` 在原 UI **不可达**
> （反编译与主城 UI 树均无 401/家园图鉴入口，见 §6）。
> 断言基线：`vertical_slice` **418 ×2**、`persistence_check` **266**（phase 63 重写）、
> build / `--self-test` / ctest 1/1 全绿；schema **v52**（本模块 v51，M41 升至 v52）。

---

## 1. 目标与范围

补全 `PM_HomeLandManager`（`xml/home/*`）剩余的 7 条 STUB 命令：

| 请求 | 应答 | 请求体 | 应答体 |
|---|---|---|---|
| `cs_home_up_stage` `0x5145` | `sc_home_up_stage` `0x5146` | 空 | `u8 status` |
| `cs_home_task_info` `0x514B` | `sc_home_task_info` `0x514C` | 空 | `u16 n + n × PM_HomeTaskData` |
| `cs_home_task_operate` `0x514D` | `sc_home_task_operate` `0x514E` | `u8 op,u32 templateID,u16 count,count×u64 gerUID,u32 roleID` | `u8 status` |
| `cs_home_bounty_task_info` `0x5150` | `sc_home_bounty_task_info` `0x5151` | 空 | `u16 n + n × PM_HomeTaskData + u32 acceptNum + u32 acceptMax` |
| `cs_home_cirrus_info` `0x5152` | `sc_home_cirrus_info` `0x5153` | `u32 roleID` | `u32 flag,u16 n + n × PM_HomeCirrusData` |
| `cs_home_cirrus_fight` `0x5154` | `sc_home_cirrus_fight` `0x5155` | `u32 index` | `u8 status`（`<2` 时 `u16 + sc_fight` 结构） |
| `cs_home_cirrus_operate` `0x5156` | `sc_home_cirrus_operate` `0x5157` | `u32 op,u32 index,u64 gerID` | `u8 status` |
| `cs_home_exchange` `0x5159` | `sc_home_exchange` `0x515A` | `u32 left,u32 right` | `u8 status` |

另有一条服务端主动推送：

- `sc_role_update_homeland` `0x279F`：`u32 家园点`，客户端写入
  `TK_RoleData::setHomelandPoint (+0xB8)`；也是 `sc_role_info` 第 51 字段
  （`homeland_point`）的实时增量。

不包含：`PM_HomeLandInterface`（`cs_homestead_*` 0x4EED/0x4EFA/0x4EFF/0x4F04/
0x4F09/0x4F0B/0x4EEF）与 `PM_HomeBossManager`（0x3D55..0x3D5F）两条独立模块；
也不包含批量补全剩余协议桩的 B8（本轮只登记、不实施）。

---

## 2. 反编译与客户端状态机依据

- `cs_home_task_operate`（`PM_HomeLandManager/cs_home_task_operate.c`）：
  `WriteUINT8(0)`, `WriteUINT16(0x514D)`, `WriteUINT8(op)`, 两个 u32 与
  `vector<u64>`；应答号存 `this+0x20`（0x514E）。`PM_LayerHomeTaskDetail` 调用点确认
  op：`onStartMission` = 1、`onBountryStart` = 1、`commit` = 2、`onStopTask` = 3；
  四个调用都先传 `getTaskTemplateID()` 与 `getRoleID()`，再传 `vector<u64>`。
- `sc_home_task_operate`（`0x514E`）只读 `u8 status`：1 成功刷新列表，2/3/4/6 弹提示，
  5 读 `needDountyWinRate` 分支。`sc_home_task_info`（0x514C）填 `mgr+0x30`，
  `sc_home_bounty_task_info`（0x5151）填 `mgr+0x38` 并在尾部读 `acceptNum`、`acceptMax`
  （`mgr+0x80/+0x84`），客户端合成自己的任务列表；`onBountryStart` 在
  `acceptNum >= acceptMax` 时拒绝。
- `PM_HomeTaskData::init` 的线序（`vertical_slice.read_home_task_row` 逐字段校验）：
  `u32 templateID, u8 quality, u32 taskLevel, u16 targetNum + targetNum×u32 targets,
  u32 timeout, u32 finishTime, u32 point, TK_RewardData reward, u8 state, u32 roleID,
  u16 n + n×u64 gerUIDs, u16 n + n×u32 gerTypes, u16 n + n×u8 gerQualities,
  u16 n + n×u32 gerLevels, u32 ownerRoleID, u32 nameID, u32 roleLevel,
  string ownerName, string dashouName`。字符串为 `u16 长度 + bytes`。
- `TK_RewardData::init`：`u32 coin,roleExp,gerExp,gold,reputation`，`u16 nItems` +
  `nItems × {u16 typeID,u16 level,u8 rank,u16 num}`，`u16 nGers` +
  `n × {u16 typeID,u16 level,u16 star}`；`WriteRewardInfo` 与 `read_reward_blob` 对齐。
- `sc_home_info`（0x5142）只允许 1..8 的 build type；家园主城 `sc_home_info` 的
  建筑行与 `xml/home/home` 三状态×三建筑×10 级一致；`ScHomeInfo` 的城点字段是
  `homeland_win_rate`，不是家园点。
- `xml/home/home_state` 含两份 `<home>` 块：state 1 要求 `item 20045 ×990000` 与
  build type 1/2/3 各 10 级；state 2 要求 `item 20045 ×2500000` 与 build 1/2/3
  各 20 级。`PM_LayerHomeLandBook::onResetWnd` 用 `TK_RoleData::getHomelandPoint`
  比对这一行，而 `xml/item/item` 第 8621 行里 `20045` 名为「家园物资」（Stack
  999999），所以服务端同时接受：优先扣家园点，否则扣家园物资 20045，满足两种客户端
  门槛判定；`sc_home_up_stage` 的 status 1 成功 / 2 拒绝，非 1 时客户端弹
  `TK_TextMgr` 文案 `"20000521"`。
- `xml/home/homecirrus` = 8 个 `<HomeCirrus pos=1..8>`：每行 `dungeon.rolelv` /
  `cirruslv` / `minlv`、`<Ger ger1..ger6>` 六候选精灵类型、`<chancereward>` 与
  `<mustreward>` 的扁平奖励行（type 1 物品、type 2 精灵）。`PM_HomeCirrusData::init`
  线序：`u32 index,u32 needRoleLevel,u32 needCirrusLevel,u8 isWin,u32 timeStamp,
  u64 gerID,u8 costType,TK_RewardData,u32 needTiLi,u32 needGold,u32 gerType,
  u32 gerQuality`。
- `PM_LayerHomeMotengProduce`：`onTiLiClicke` 切 op=1，`onGoldClick` 切 op=2，
  `onProduceClick` 发 `cs_home_cirrus_operate(op, cirrusIndex, +0x2c0 gerID)`；
  `onResetWnd` 把 `needGold` 与 `getGold/getGoldBoune`（钻石钱包）比较，所以
  op 2 消耗**钻石**而非金币。`PM_NodeHomeMoTengMission::onFunctionClick` /
  `PM_NodeHomeMotengDetail::onFightClick`：`isWin 0` 可开打，`isWin 1` 只能生产，
  `isWin 3` 只有 `cirrusIndex == 8` 可重打。
- `PM_LayerHomePointExchange`：`onOKClick` 发
  `cs_home_exchange(+0x290, +0x28C)`；计数输入夹 0..1000，`onResetWnd` 显示
  `count × 100` 家园点。服务端实现同口径。
- 状态码（由各 `onServerMsgRecv` 读 `u8` 分支及调用点汇总）：
  - 家园任务/悬赏/魔藤/兑换通用：`1` 成功、`2` 失败（含无角色/参数坏）。
  - 魔藤生产：`1` 成功、`2` 失败、`3` 资源不足（体力/钻石）。
  - 任务：`1` 成功、`2` 失败、`4` 选中精灵不归本角色、`5` 胜率不足（保留码，
    本实现未主动产生）、`6` 悬赏接取上限已满。

---

## 3. 服务端规则

### 3.1 `cs_home_up_stage`（0x5145）

1. 无角色/未知阶段/超过 `home_states().size()+1` → 2。
2. 先查 `xml/home/home_state` 当前 state 的 build 需求（build type ≤8 且
   `homeland_builds[type] >= level`）。
3. 再查 item 需求：`homeland_point >= count` 或背包 `item_count >= count`，任一
   不满足 → 2（不扣任何东西）。
4. 满足则逐条扣除（家园点优先，否则扣对应道具），`homeland_stage++`，标记
   `homeland_dirty` 并在返回前 `SaveRole`。
5. 回包前 pre-push：有扣点时推 `0x279F`，有扣道具时推 `0x2976` item 数量帧，
   随后推 `sc_home_info 0x5142`；最后回 `u8 1`。

### 3.2 家园任务与悬赏（0x514B / 0x514D / 0x5150）

- **种子**：角色首次查询时 `EnsureHomeTasks` 懒生成并落库：自己的任务 7 条
  `template_id 101..107`（`quality 1..7`、`task_level/role_level = quality×10`、
  `target_num=3`、`point = 200000×quality`、`name_id = 1+(i%7)`、`owner/assignee = role`、
  `state=1`）；公共悬赏 5 条 `template_id 201..205`（quality 1..5 循环、
  `owner_role_id = 0x40000000+i`、`state=3`、`timeout=now+3600`）。两类
  `template_id` 空间不重叠，`home_task` 表主键 `(role_id, template_id)`。
  种子同时标 `home_tasks_dirty` 与 `homeland_dirty`。
- **目标占位**：每行固定三个目标槽；目标精灵类型从 `home_cirrus` 的 `ger_types`
  池按 `(template_id + quality)` 轮转，三组数组长度均 3（与 `target_num=3` 一致）；
  未选精灵时 `ger_uids` 为空；`ger_uids` 为三项 `u64`（0 占位）。
- **`OnHomeTaskInfo` / `OnHomeBountyTaskInfo`**：读取前先 `AdvanceHomeTasks`：
  到期 `state 2`（自己任务）发 `point`、回 `state 1` 并清 assignee/timeout/ger；
  到期 `state 3` 自己的悬赏回 `state 1`，公共悬赏只刷新 `timeout=now+3600`；
  到期 `state 4` 被接悬赏发 `point` 并重置为自己 `state 1` 或公共 `state 3`
  （公共重设 assignee=owner、timeout=now+3600）。家园点变化时 pre-push
  `0x279F`；只返回对应 `kind`（0 自己 / 1 悬赏），悬赏尾部
  `acceptNum =` 非自己发布的 kind1 且 `assignee==role` 的 `state 2/4` 行数，
  `acceptMax = 3`。
- **`OnHomeTaskOperate`**：
  - 线序严格为 `u8 op, u32 templateID, u16 count, count×u64, u32 roleID`；
    `count > 3`、读失败或角色无效回 2。
  - `op 1`（开始）：自己任务须 `state==1` 且 `roleID == assignee`；悬赏须
    `state==1/3`、`roleID == owner_role_id`、非自己发布且未超上限 3；选中 `u64`
    （非 0）须归本角色，否则 4；悬赏满 3 回 6；成功自己置 `state=2`、悬赏置
    `state=4`，`assignee=role`、`timeout=now+3600`、`finish_time=3600`，保存
    三类 `ger_uids`。
  - `op 2`（悬赏上架）：仅自己的 `state==1` 且 `roleID == assignee`；置
    `state=3`、保留本人 assignee、刷新 timeout、清 `ger_uids`，不发家园点。
    已开始/已上架/悬赏行均拒绝回 2。
  - `op 3`（停止）：仅自己 `state==2` 或已接悬赏 `state==4` 且
    `roleID == assignee`；自己回 `state=1`、timeout=0，悬赏还给大厅回 `state=3`
    并刷新 timeout，清 `ger_uids`；已上架 `state=3` 拒绝。
  - 成功后先 `SaveRole`，kind0 成功再 pre-push `0x514C` 最新任务帧，然后回 1；
    失败只在有 `AdvanceHomeTasks` 变化时落库。

### 3.3 魔藤 `cs_home_cirrus_info` / `fight` / `operate`

- **`OnHomeCirrusInfo`**：请求 `u32 roleID`；`roleID==0` 或等于自己 → 返回自己、
  `flag=0`；非 0 且为他人 → `ResolveHomeRole` 读/造离线角色并 `flag=1`（找不到时
  `flag=1, n=0`）。返回 8 行 XML 行，奖励由 `WriteHomeCirrusRewardBlob` 扁平化
  （金币/钻石/徽章合并到 `TK_RewardData` 的 coin/gold/badge，其它 item 保留条目，
  精灵进 gers）。行里的 `ger_type/ger_quality` 优先取当前 `ger_id` 对应的精灵，
  否则从 `<Ger ger1..6>` 找第一个已知精灵类型，回退 starter。
- **`OnHomeCirrusFight`**：`index 1..8`；`isWin==1/2` 拒绝，`isWin==3` 仅 index 8
  允许再战；成功置 `isWin=1, timestamp=0, gerID=0, costType=0` 并 `SaveRole`。
  对手取 XML 第一个已知 `ger_types`，等级夹 1..10；玩家取首发精灵，
  `ResolveBattle` 生成战斗块；回包 `u8 1 + u16 0 + WriteStructDatas(..., true)`，
  失败回 `u8 2`。
- **`OnHomeCirrusOperate`**：请求 `{u32 op,u32 index,u64 gerID}`。
  - `op 1`（体力）/ `op 2`（钻石）：要求 `isWin==1 && timestamp==0`；`gerID` 非 0
    须归本角色；`needTiLi(index) = 1+(index-1)/2`，`needGold(index)=1000×index`
    （op 2 扣**钻石**）；不足回 3；成功置 `costType=op`、`timestamp=now+1`、
    `gerID`，`home_cirrus_dirty` 并 `SaveRole`；op1 pre-push `0x2782` 体力，
    op2 pre-push `0x277D/0x277F/0x27C3` 钻石钱包，回 1。
  - `op 3`（领取）：要求 `isWin==1 && timestamp!=0`；按 XML 奖励发物品/货币/精灵，
    精灵上限 200；捕获 `CaptureGerBookOwnedState` 后推 `PushItems`/`PushCurrency`/
    `PushGersNew` 及 `PushGerBookAcquired`（图鉴/宝典行 diff）；置
    `isWin=3, timestamp=0, gerID=0, costType=0`，`SaveRole` 先于回包，回 1。
  - 其它 op / 坏包回 2。

### 3.4 `cs_home_exchange`（0x5159）

- 读 `u32 left, u32 right`；两者均 ≤1000 且不能同时为 0，否则 2。
- 合计 `units = left + right`，价格 `units × 100` 家园点；余额不足回 2。
- 扣点、`GrantRewards` 发 `item 20045 × units`；保存后 pre-push item 帧与
  `0x279F` 新余额，回 1。写入失败回 2。

---

## 4. 数据模型与持久化（schema v51）

- `Role::homeland_point`（`homeland.homeland_point INTEGER NOT NULL DEFAULT 0`）：
  `sc_role_info` 字段 51、`0x279F` 推送值；`homeland_dirty` 时随 `SaveRole` 写入。
- `home_task` 表：`role_id, template_id, kind(0 自己/1 悬赏), quality, task_level,
  target_num, point, name_id, state, assignee_id, owner_role_id, role_level,
  timeout, finish_time, ger1, ger2, ger3`，主键 `(role_id, template_id)`；
  `LoadHomeTasks` 只在启动加载，`SaveHomeTasks` 先 DELETE 后逐行插入；dirty 随
  `SaveRole` 事务提交并清除。
- `home_cirrus` 表：`role_id, cirrus_index, is_win, timestamp, ger_id, cost_type`，
  主键 `(role_id, cirrus_index)`；`SaveHomeCirrus` 固定写 8 行（0 值行也写，
  重启后回到未挑战状态），同样先 DELETE 再插。
- 迁移 v50→v51：`ALTER TABLE homeland ADD COLUMN homeland_point ...` +
  `CREATE TABLE IF NOT EXISTS home_task/home_cirrus`；v36/v37/v38 旧库 fixture
  均先 `DROP TABLE home_task/home_cirrus` 与 `ALTER TABLE homeland DROP COLUMN
  homeland_point`，验证可完整升级；另有一份真正的 v50 fixture（去掉新表/列、
  `user_version=50`）启动迁移回 v51，断言 `homeland` 旧行不变、新列默认 0、两表存在。
- 持久化断言 phase 63（3 条重写）：新角色种子 7 自己（state1）+5 公共悬赏
  （state3）→ 开始/停止 101（校验 pre-push `0x514C`）、开始 103 计时、op2 上架
  102 为 state3、接取 201/202（state4）并停止 201 还给大厅、魔藤打/生产 index1、
  兑换余额不足先拒 → 检查 SQLite `homeland_point`、`home_task=12`、
  `home_cirrus=8` 与 row1 `(1,ts,ger,1)` → SQL 把 103/202 timeout 回拨后 SIGKILL
  重启，读取任务/悬赏触发 `AdvanceHomeTasks` 结算并 pre-push `0x279F`：103 回
  state1、202 回 state3、`homeland_point` 增加两条 task point，再兑换 10+15=25
  单位扣 2500 点发 20045×25；状态、计分与背包经 SIGKILL 保持；重启后领取魔藤
  回 1 且 `isWin=3`，再 SIGKILL 仍为 3；v50→v51 迁移断言通过。

---

## 5. 改动文件

- `include/pkq/catalog.hpp` / `src/catalog.cpp`：`HomeStateProto` /
  `HomeCirrusProto`、`FindHomeState` / `FindHomeCirrus`，解析 `xml/home/home_state`
  （2 状态）与 `xml/home/homecirrus`（8 行、候选精灵与扁平奖励）。
- `include/pkq/domain.hpp`：`Role::homeland_point`、`HomeTask`、`HomeCirrusState`、
  `home_task/home_cirrus` 容器及 dirty 标志。
- `include/pkq/world.hpp`：7 条命令常量、`kScRoleUpdateHomeland=0x279F`、状态/操作枚举、
  `kHomeTaskAcceptMax=3`、`kHomeTaskDurationSeconds=3600`、`kHomeTaskPointPerQuality=200000`、
  兑换消耗 `100/单位`、上限 `1000/侧`。
- `src/world.cpp`：上述 7 个 handler、任务种子/推进/查找、魔藤行/奖励写帧、
  兑换等辅助函数；dispatch 接入；`WriteRoleSnapshot` 字段 51 改为真实
  `homeland_point`；家园魔藤 op2 改扣钻石；`WriteHomeTaskInfoPayload` 统一查询/推送
  帧；任务状态机按 0x514D 客户端 op 语义落库并在成功后 pre-push `0x514C`；
  `EnsureHomeTasks` 标 `homeland_dirty`，每次状态修改先 `SaveRole` 再回包，家园点/
  物品/图鉴推送走 pre-push。
- `include/pkq/repository.hpp` / `src/repository.cpp`：`kSchemaVersion=51`，
  v50→v51 迁移、`Load/SaveHomeTasks`、`Load/SaveHomeCirrus`、`homeland_point`
  读写，以及 `SaveRole` 事务汇总。
- `tools/vertical_slice.py`：新增 7 条命令 helper、`read_home_task_row` /
  `read_home_cirrus_row` / `read_reward_blob`、推送缓冲表加入 `0x279F` / `0x514C` /
  `SC_HOME_INFO`；覆盖任务状态机（开始/停止/悬赏上限 6/上架/拒绝/结算前无点推送）、
  魔藤 fight/produce/claim、兑换拒绝与 up_stage 扣 20045 gate，当前全量 **418 ×2**。
- `tools/persistence_check.py`：`SCHEMA_VERSION=51`（后随 M41 到 52）、phase 63 重写
  三条（任务状态机/pre-push + 计时结算跨 SIGKILL + 魔藤第二次 SIGKILL）、
  v36/v37/v38 fixture 同步清理新表/新列，当前总计 **266**。
- `frame.hpp` / `src/main.cpp`：无需改动（7 对均相邻 +1；`--self-test` 现有基线通过）。
- `protocol.yaml`：已有 7 条条目，无需改动。

---

## 6. 验证记录与遗留

- 基线（改前）：`vertical_slice` 381×2、`persistence_check` 238、schema v50。
- 改后（2026-12-22）：build / `--self-test` / ctest 1/1 / `vertical_slice` **418×2**
  （同库重启两轮全绿）/ `persistence_check` **266**；`stub_report.py --no-log`
  确认 7 条不再计为 STUB；schema 当前 v52。
- arm64 原 UI 已验：家园任务大厅（`0x514B` 7 行、`0x5150` 5 行、`0x514D`
  开始/停止/上架/悬赏上限/计时结算流程）、魔藤 `0x5152` 8 行/`0x5154` 战斗/
  `0x5156` 体力生产与领奖、`0x5159` 积分兑换。
- 不可达：`cs_home_up_stage 0x5145` 原 UI 不可达——`PM_LayerHomeLandBook::onLevelUpClick`
  是唯一调用点，`PM_LayerHomeLandBook` 仅由 `PM_LayerHomeMainStruct::onWorkBookClick`
  打开，而 `PM_LayerHomeMainStruct` 只在 `PM_LayerHomeLandBook::onCloseClick` /
  `toGoHome` 中创建；`PM_LayerHome::initFunctions` 无 401（家园）绑定，主城
  `PM_LayerHome` UI 树实测无 401/家园节点（仅 `PM_NodeFunctionShow` 种植园建筑），
  证据截图 `artifacts/b7_20261221/m33_up_stage_main_city_20261222.jpg`。
  B8 剩余 187 条协议桩覆盖仅登记，未实施。
