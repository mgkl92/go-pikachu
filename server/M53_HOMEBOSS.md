# M53 · 家园首领 HomeBoss 只读快照（切片 1）

状态：切片 1 已落地（2026-12-23）。无 schema 改动，`SCHEMA_VERSION` 仍 60。

## 1. 目标与边界

`PM_LayerHomeLandMain::onLoadingScene` 进入家园场景后会发 `cs_homeboss_info 0x3D55`；
此前 `World::ShouldAnswer` 把它静默（见 `M22_HOMELAND_FARM.md` §4.2），因为 generated
stub 回了一个全零 `0x3D56`，客户端 `PM_NodeHomeBossBoss::init` 去取
`PM_HomeBossImage::getCard()` 时空指针崩溃。

本切片只打通**只读关闭态**：

- 解除 `0x3D55` 静默，按反编译布局实现 `cs_homeboss_info 0x3D55 → sc_homeboss_info 0x3D56`；
- 实现 `cs_homeboss_self 0x3D5B → sc_homeboss_self 0x3D5C`；
- `0x3D56` 固定回两条合法的 `PM_HomeBossData` 关闭行（`activTime=0`），`bossType`/`dungeonID`
  落在 `xml/description/homeemail` 真实条目上，任何后续路径都不会拿到 null card；
- `0x3D5C` 回 `(fightTimes=0, buyTimes=0, maxTimes=0)`，关闭攻击/购买次数面板。

**不在本切片**：`0x3D59 → 0x3D5A` 攻击、`0x3D5D → 0x3D5E` 买次数、`0x3D5F → 0x3D60`
领奖仍保持 generated stub；不猜血量、次数、成本、奖励，也不写 `role_daily`，
日常条件 `601`（挑战 1 次家园首领）仍待切片 2。无协议状态需要持久化。

## 2. 反编译证据

客户端 `PM_HomeBossManager` 在构造时把 `0x3D56 / 0x3D5A / 0x3D5C / 0x3D5E / 0x3D60`
注册到 `onServerMsgRecv`，分派到 `sc_homeboss_info / attack / self / buy_times /
get_reward`；请求与回包均为 request+1。

- `PM_HomeBossManager::sc_homeboss_info @0x13ebd7c`：无条件连续 `PM_HomeBossData::create`
  两次，分别 `setBossNum(1)`、`setBossNum(2)`，存入 `this+0x1a8` / `this+0x1b0`。
- `PM_HomeBossData::update @0x13eb93c` 读取顺序（即 `0x3D56` 每行的线序）：
  1. `u32 activTime`
  2. `u32 fromeRole`
  3. `u32 ownRole`
  4. `u8 isRead`
  5. `u8 rewardState`
  6. `PM_RewardInfo`：`5 × u32` 标量 + `u16` 物品行数 + `u16` 精灵行数
  7. `u8 bossType`
  8. `u8 dungeonID`
  9. `u64 totalBlood`
  10. `u64 nowBlood`
  11. `string ownRoleName`
- `PM_LayerHomeLandMain/sc_home_boss_info` 与 `PM_LayerHomeMainStruct/sc_home_boss_info`
  都遍历 manager 的 `getBoss1 / getBoss2`：`activTime == 0` 时不建 boss/email/box 节点；
  `PM_NodeHomeBossBoss::init` 依赖 `bossType`、`dungeonID` 和 `PM_HomeBossImage`。
- `PM_HomeBossManager::sc_homeboss_self @0x13ec3e8`：
  `u8 fightTimes`、`u8 buyTimes`、`u16 maxTimes`，随后 `maxTimes × u16 buyCost`。
- `xml/description/homeemail` 的 `<bosstype>` 提供 1..3 三种 boss 卡面；
  `<dungeuons>` 的 `dungeonID` 1..5 在每个 bossType 下都有条目（如 1/1 → key 11、
  2/1 → key 21）。所以关闭行用 bossType `1 / 2`、dungeonID `1` 即使被 UI 解析也非空。

## 3. 服务端实现

- `include/pkq/world.hpp`：新增
  `kCmdHomeBossInfo 0x3D55 / kScHomeBossInfo 0x3D56`、
  `kCmdHomeBossSelf 0x3D5B / kScHomeBossSelf 0x3D5C`、
  `kHomeBossTypeRocket=1 / kHomeBossTypeFriend=2 / kHomeBossClosedDungeonId=1`。
- `src/world.cpp`：
  - `World::ShouldAnswer` 删除 `case 0x3D55: return false`；
  - `HandleCommand` 接入两个新 handler；
  - `OnHomeBossInfo` 读取请求 `u32 targetRoleID`（0=自己家园，其他值=好友家园；只读
    快照对两者一致），写两条关闭行：`activTime/fromeRole/ownRole/isRead/rewardState/
    PM_RewardInfo/totalBlood/nowBlood` 全 0，`bossType=1,2`，`dungeonID=1`，
    `ownRoleName=""`；单帧 payload 116 字节；
  - `OnHomeBossSelf` 忽略空请求体，回 `(0, 0, 0)`（4 字节，无 buyCost 行）。
- `protocol.yaml` 补齐 `cs_homeboss_info` 两条 `PM_HomeBossData` 的响应字段，
  `cs_homeboss_self` 的 `u16 maxTimes` 计数。
- 不改数据库、不推任何 `sc_*` 推送；`quest/task` 状态不变。

## 4. 验证

- `cmake --build build -j`、`./build/pkq-server --self-test`、`ctest --test-dir build --output-on-failure`：
  通过。
- `python3 tools/skill_coverage.py --no-aux --self-check`：`SELF-CHECK PASSED`，
  `classification_coverage: 1483/1483`。
- `python3 tools/vertical_slice.py 12392 slice_m53`：**449 PASS / 0 FAIL**（新增 1 条
  M53 断言：`0x3D5B` 回 4 字节零值，`0x3D55` 对 target 0 与自己 role id 均回 116 字节
  两条合法关闭行，无尾随字节）。
- `python3 tools/persistence_check.py --port 12393 --db /tmp/pkq_m53_persist.db`：
  **321 PASS / 0 FAIL**（phase 88 新增 2 条：新角色收到关闭快照；SIGKILL 重启后字节完全一致）。
- `python3 tools/stub_report.py --no-log`：**300 implemented / 956 stubs**
  （原 298/958，新增实现 `0x3D55`、`0x3D5B` 两个命令）。
- `git diff --check` 通过。

## 5. 剩余与下一步（切片 2）

仍需先定口径再实现，避免猜测：

1. `cs_homeboss_attack 0x3D59 → sc_homeboss_attack 0x3D5A`：`PM_HomeBossManager::sc_homeboss_attack
   @0x13ebfa4` 读 `u8 flag`；`flag==1` 时 `u16 + TK_NetStructFight::sc_fight_request + u16`，
   `this[0x208]--`，`activTime` 时更新 `PM_HomeBossData`，随后读 `u16` + 可选 `PM_RewardInfo`
   并 `pushScene(PM_LayerDoubleBattle)`；`flag==2` 只 toast。需要先确定 fightTimes 上限、
   boss 队伍、血量/奖励与失败码，并写 `role_daily` 新 key 接入条件 `601`
   （`xml/task` 40032/40046/40064，需同步 `EvaluateTask` 与 `0x4E8C`）。
2. `cs_homeboss_buy_times 0x3D5D → sc_homeboss_buy_times 0x3D5E`：消费与 `maxTimes / buyCost`
   阶梯需官方配表/反编译证据；`0x3D5F → 0x3D60` 领奖状态与奖励表同样待定。
3. 条件 `601` 仍列在 `M16_TASK.md` 剩余项；充值 `140`/`125` 仍缺 `xml/shop/pay` 本地口径。
