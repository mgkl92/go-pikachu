# M15 旧签到 / 登陆礼包（113，xml/sign）

> 状态：**已落地协议级 + 持久化断言**（schema v47，2026-12-20）。
> 数据管理者 `PM_DailyRewardDataManager`，入口功能类型 **113**
> （`PM_DailyInterface` 0x71 → `createFunctionDialog` →
> `PM_DailyRewardMainLayer`，`ccbfiles/gui_reward_daily.ccbi`）。
> 本文只描述旧签到这一套；818「新签到」见 `M15_DSIGN.md`，两套表/状态互不影响。
> 本轮**未跑 arm64 原 UI 验收**（协议级 + 持久化断言覆盖，不做 Frida 伪造）。

---

## 1. 目标与边界

**目标**：登录/打开面板发 `cs_sign_reward_info 0x50DD`，返回当前月的日签列表
（1..当月天数）和累计签到奖励档位（5/10/15/20/25，30 天月再加 30）；点未签的下一天
发 `cs_sign_reward(1, signCount)`，按 `xml/sign` 对应行发奖、按本地日期记一次；
点累计奖励发 `cs_sign_reward(2, threshold)`，累计天数够且未领时发奖。

**与 818 新签到的区别**：

| | 113 旧签到（本文件） | 818 新签到（`M15_DSIGN.md`） |
|---|---|---|
| 管理者 | `PM_DailyRewardDataManager` | `PM_NewDailyRewardDataManager` |
| 命令 | `0x50DD/0x50DE`、`0x50E0/0x50E1` | `0x4206` 起一排 |
| 签到顺序 | 严格按 `sumSignCount+1` 顺序签，一天一次 | 按本地日期 `mday` 签 |
| 奖励表 | `xml/sign` 的 `<sign day=N>` | 同表 + `sign_lottery` |
| 状态表 | `legacy_sign` / `legacy_sign_sum`（v47） | `daily_sign` / `dsign_*` |

`TK_LayerDailyReward` 的 `cs_daily_get_list 0x2AF9` / `cs_daily_draw 0x2AFD`
（`xml/item/reward_daily`）是**另一套**日常奖励面板，仍为 STUB，不在本文件范围。

---

## 2. 反编译证据（`libgame_arm64.so`）

| 请求 | 处理函数 | 应答 | 解析函数 |
|---|---|---|---|
| `cs_sign_reward_info` 0x50DD（空体） | `@0x133dAA4` | 0x50DE | `sc_sign_reward_info @0x133dB64` |
| `cs_sign_reward` 0x50E0 `{u8 type, u8 signCount}` | `@0x133d2C8` | 0x50E1 | `sc_sign_reward @0x133d3B0` |

- `PM_DailyRewardDataManager` 构造函数注册 0x50DE/0x50E1 两个响应对象，
  `onServerMsgRecv @0x133dffc` 跳过 `u16+u8` 头后按命令分发。
- `cs_sign_reward_info @0x133dAA4` 调用者是 `TK_SceneLoading::initDataOnFrame`
  （登录加载必发）；请求体为空（`WriteBegin/WriteUINT8(0)/WriteUINT16(0x50DD)/WriteEnd`）。
- `cs_sign_reward @0x133d2C8` 依次 `WriteUINT8(type)`、`WriteUINT8(signCount)`；
  调用者：
  - `PM_DailyRewardMainLayer::onToGetReward @0x1344Bd4`：`cs_sign_reward(2, signCount)`；
  - `PM_NodeDailyReward::onIconClick @0x1A85Adc`：`cs_sign_reward(1, signCount)`；
  - `PM_NodeSumDailyRewardUnit::onCommitClicked @0x1C29C50`：
    `cs_sign_reward(2, signCount)`。
- `sc_sign_reward_info @0x133dB64`：清空两张数组，读 `u8 status`；仅 status==1
  时读两个 `u16 count` + `PM_SingleSignReward` 行，最后读 `sumSignCount` 与
  `isGetSignReward`（`getIsGetSignReward` 返回 `+0x2a`）。
- `sc_sign_reward @0x133d3B0`：读 `u8 status, u8 type, u8 signCount`；status==1
  时读 `u16 count` + reward 行，并在两张数组里把匹配 `signCount` 的行
  `setIsGet(1)`，再弹 `TK_MessageTitleWithDetail`（名字用
  `ItemManager::getItemTempleteByID` / `TK_GerManager::getGerRealNameWithType`）。
- `PM_RewardView::readRewardTemplateValue` 的 wire 行形状与 818 完全相同：
  `u8 kind`（1 金币/2 钻石/3 徽章/4 经验?/5 宠物经验/6 道具/7 精灵）+
  `u32`（kind≥6 时 `id<<16 | count`，否则数量）。

### 2.1 客户端 UI 推断出的规则

- `PM_DailyRewardMainLayer::tableCellAtIndex @0x13455B0`：
  月签列表每行 5 格；每格状态由 `sumSignCount`（`getSumSignCount`）比较：
  - `signCount > sumSignCount` 且 `signCount == sumSignCount+1` 且
    `getIsGetSignReward()==0` → 可签（status 1，按钮才会发 type 1）；
  - 否则未解锁；`signCount <= sumSignCount` → 已签（status 3）。
  因此服务端要求 `signCount == signed_days + 1` 且一天只能签一次。
- `PM_DailyRewardMainLayer::onResetWnd @0x134BBdc`：进度条在当月天数
  `< 30` 时按 `sumSignCount * 4`（分母 25），`>= 30` 时按
  `sumSignCount * 100 / 30`（分母 30）；累计箱数即命中此规则。
- `PM_DailyRewardMainLayer::changeBoxStatus @0x13487F8` / `getBoxStatusFrame
  @0x13484B0`：累计奖励有 5 个（<30 天月）或 6 个（≥30 天月）箱子；按钮
  `OnMenuClick1..11` 从 `getSumSignArray()` 取 `objectAtIndex(N-1)`，未领且
  `signCount <= sumSignCount` 才可提交。
- `PM_DailyInterface::onServerMsgRecv` 是空桩；`PM_DailyInterface::createFunctionDialog`
  创建 `PM_DailyRewardMainLayer`。

---

## 3. 服务端模型（schema v47）

- **reward 表**：沿用 `catalog_->FindDailySign(day)` 解析的 `xml/sign`
  （day 1..31，`rewardtype=1`，`rewardvalue` 为 `xml/item` id，`rewardnum` 数量），
  发奖走 `GrantRewards` / `WriteRewardValue`。
- **月签状态**：`Role` 新增
  `legacy_sign_month`（YYYYMM）、`legacy_sign_days`（已顺序签到的天数 N，
  即 `sumSignCount`）、`legacy_sign_last_day`（最后签到本地 YYYYMMDD，
  即 `isGetSignReward`）、`legacy_sign_sums`（本月已领累计档位）与 dirty 标志。
- **新表**（v46→v47 迁移）：
  - `legacy_sign(role_id, month, signed_days, last_day, PRIMARY KEY(role_id, month))`
  - `legacy_sign_sum(role_id, month, threshold, PRIMARY KEY(role_id, month, threshold))`
  `LoadRoleByAccount/LoadRoleById` 调 `LoadLegacySign` 读最新 month 行和该 month 的
  thresholds；`SaveRole` 内 `SaveLegacySign` 在同一事务 upsert。
- **月份切换**：`EnsureLegacySignMonth` 发现当前本地 YYYYMM 与表中不同，就在内存
  重置 `signed_days/last_day/sums` 并标 dirty（旧月行保留）。
- **发奖/顺序**：
  - type 1：要求 `last_day != 今天`、`1 <= signCount <= 当月天数`、
    `signCount == legacy_sign_days + 1`；成功后 `signed_days = signCount`、
    `last_day = 今天`，发 `xml/sign[signCount]`。
  - type 2：`signCount` 必须是当月合法档位（`[5,10,15,20,25]`，当月天数 ≥30 时
    加 30）、未领过且 `legacy_sign_days >= signCount`；成功后记录 threshold 并
    发 `xml/sign[signCount]`。
  - 失败统一回 `u8 2 + u8 type + u8 signCount`（3 字节）；type 非 1/2 也拒绝。
- **日志**：`[world] sign reward info …`、`[world] sign reward …`。
- 与 `daily_sign`（818）完全独立；113 不写 `daily_sign`，818 不写 `legacy_sign`。

---

## 4. 断言

- `--self-test`：`ResponseCommandFor(0x50DD)==0x50DE`、`ResponseCommandFor(0x50E0)==0x50E1`。
- `vertical_slice`：
  - `0x50DD` status 1、月签行数 28..31 且每行 reward 与 `xml/sign` 对得上、
    累计档位 `[5,10,15,20,25(,30)]`、初始 `signed=0/today=0`；
  - `0x50E0(1,1)` 成功并核对金币/背包变化；`info` 变 `signed=1/today=1`；
  - 重复签、跳签、同日再签下一格、未达 5 天领累计箱、非法档位、非法 type 均回 3 字节拒绝且不改状态。
- `persistence_check` phase 57：
  - 新角色 day1 成功并写 `legacy_sign(month,1,today)`，`legacy_sign_sum` 0 行；
  - 停服把 `signed_days` 种到 5，重启后 `0x50E0(2,5)` 成功发 day5 徽章 200000、
    写 `legacy_sign_sum` threshold 5，重复拒绝；
  - SIGKILL 后 `legacy_sign/legacy_sign_sum`、`signed_days/last_day`、金币/徽章保持；
  - v38→v47 迁移测试先 DROP 两新表，再断言迁移创建且为空。
- 当前总数：`vertical_slice` **332 ×2**，`persistence_check` **223**。

---

## 5. 未做

- **arm64 原 UI 验收**：113 入口 `PM_DailyInterface`（主城悬浮页第二屏）有
  `createFunctionDialog → PM_DailyRewardMainLayer` 链，需真机点开原面板确认
  月签/累计箱绘制、按钮文案、`0x50E1` 弹窗与刷新无 SIGSEGV；本轮只做了
  协议级 + 持久化断言，未用 Frida 伪造面板。
- 113 月签与累计签的“月切/跨月进度保留”真机行为未验（服务端按本地月重置并
  保留旧月行）。
- `TK_LayerDailyReward` 的 `0x2AF9/0x2AFD`（`xml/item/reward_daily`）仍 STUB，
  与本文件不是同一面板。
