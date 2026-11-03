# M6 交接：主城 → 试炼窟 → 世界BOSS

> 给下一个会话的自包含提示词。M5 已完成；M6 已打通
> “世界BOSS → 战斗 → 结算”，但结算里的“造成伤害/剩余回合”仍是固定值。
> 下一轮从 `PM_LayerAllResult` 的结算入口开始，**先跑现成探针**，不要重新猜。

---

## 1. 目标与当前状态

- 里程碑：M1✓ M2✓ M3✓ M4✓ M5✓ **M6 进行中**。
- 已验证：
  - `bash tools/m5_launch.sh` 一键进主城（`M5 PASS`，`TK_SceneMain::init`）；
  - 主城 → 试炼 → 试炼窟 → 世界BOSS 面板；
  - `cs_nanm_fight 0x308F` → 2 单位 `structDatas` → 战斗 → 结算；
  - fix26 跳过 `showHarm2` 后，结算界面稳定、进程存活；
  - 结算显示：`剩余3回合 / 第1回合 / 推荐等级120 / 3星 / 造成伤害:0`。
- 未完成：
  1. 结算“造成伤害/剩余回合”的真实数值（**本轮首选**）；
  2. 世界BOSS 自然“挑战”按钮（state=2 会崩 `onResetWnd`）；
  3. “队伍”阵型崩溃（`PM_LayerFormationMain::RefreshCurrentLayer`）；
  4. 动作伤害（actionID=10 能播放，但结算仍 0）。
- 服务端当前默认：2 单位胜利包、`actionCount=0`、`harm=0`，**无 env**。
- 客户端当前：`fix26`（fix20 + `showHarm2` 空实现），md5 `81aca58b8e1fa4a07ea32bd3a3c5972f`。

---

## 2. 环境（每次开工）

```bash
cd ~/pi-cwd/20261023/pkq/server
export PATH="$HOME/android-sdk/platform-tools:$PATH"

# 模拟器（必须 swiftshader；Metal 会黑屏）
$HOME/android-sdk/emulator/emulator -avd pkq -gpu swiftshader_indirect \
    -no-snapshot-save -no-audio &

# 服务端（正常模式，不要加 PKQ_LOADING_SILENT）
./build/pkq-server --port 12381 --http-ports 80,11010,12380 \
    --advertise-ip 127.0.0.1 --db data/pkq.db > /tmp/pkq_srv.log 2>&1 &
```

客户端补丁 / 设备环境：

```bash
# fix26 = fix20 + showHarm2 空实现
python3 tools/patch_client_loading.py --in build/libgame_fix12.so \
    --out build/libgame_fix26.so --m6
LOCAL_SO=build/libgame_fix26.so bash tools/restart_env.sh
```

`m5_launch.sh` 默认就是 fix26，会自动校验/推送 so、启服务端、冷启动、
安装加载场景；需要换 so 时用 `PKQ_CLIENT_SO=build/xxx.so bash tools/m5_launch.sh`。

**屏幕休眠会导致 `drawScene` 不跑，Frida 安装/调用“没反应”**；
`m5_launch.sh` 已在安装前发 WAKEUP/MENU。手工跑探针前先确认：

```bash
adb shell dumpsys power | grep mWakefulness
```

---

## 3. 一键启动 + 到世界BOSS

```bash
bash tools/m5_launch.sh          # 看到 M5 PASS + TK_SceneMain::init

adb shell input tap 930 2120     # 底部“点击继续”（剧情提示）
adb shell input tap 129 222      # 左上“跳过引导”
adb shell input tap 760 2150     # 右下“试炼”
adb shell input tap 540 500      # 试炼窟第一张卡“世界BOSS”
```

要点：

- 红包弹窗：点“立即领取”→
  `adb shell am start -n net.crimoon.pm.quickgame/com.crimoon.common.ProjectTK`
  把游戏拉回前台；**不要按 BACK**（会弹退出确认）。
- 世界BOSS 面板当前是 `state=1` 准备阶段，能显示 Lv/HP/倒计时；
  战斗通过直接调用 `TK_NodeNanMan::cs_nanm_fight` 启动（探针会做）。

---

## 4. 已验证的协议（可直接依赖）

### 4.1 `sc_nanm_open`（`0x3071 → 0x3072`，24B）

`TK_EventManager::sc_nanm_open @0x1c693d0` 的读取顺序：

```
u8  -> +0x32   阶段（1=准备；2 会崩 onResetWnd；3 显示战斗结束）
u32 -> +0x34   boss id
u64 -> +0x40   HP（面板 HP 条）
u16 -> +0x48   Lv
u8  -> +0x4a
u16 -> +0x4c   “全体加攻”百分比（不是 HP；写 16960 会显示 +16960%）
u8  -> +0x4e / +0x38
u32 -> +0x6c   倒计时字段（单位还没完全对上）
u8  -> +0x70
```

`World::OnNanmOpen` 现在写：state=1、bossId=1、HP=1,000,000、Lv=10、
buff=0、endTime=now+3600。面板显示 `1000000/1000000`、`Lv:10`、准备阶段。

### 4.2 `cs_nanm_fight`（`0x308F → 0x3090`）

`TK_NodeNanMan::cs_nanm_fight @0x1de7158` 发送；`sc_nanm_fight @0x1de92a4`
按首字节 1..6 分支。首字节 1（胜利）会进入
`TK_NetStructFight::sc_fight_request` → `structDatas`。

当前 `World::OnNanmFight` 的 145B 胜利包：

```
u8  1                  ; result = win
u16 0                  ; sc_nanm_fight 前缀
u16 2                  ; structDatas 单位数

unit 1（玩家）:
  u64 uid=1
  u16 type=5020
  u8  level=10
  u64 f1=0             ; actions 位域（0 = 无动作）
  u64 f2=1000000
  u64 f3=1000000
  u64 f4=1000
  u16 pos=1
  u16 pos2=1
  u8  camp=0
  u8  0
  u8  0
  u32 harm=0           ; +0x48/0x4c：伤害百分比（0..100，12345 会 SIGABRT）
  u64 0

unit 2（敌方）:
  同上，uid=2，pos=0xFFFF（-1），camp=1，harm=0

u32 0                  ; actionCount = 0（唯一稳定值）
u32 123456             ; 结果字段 1（待映射）
u32 500000             ; 结果字段 2（待映射）
u32 1000               ; 结果字段 3（待映射）
```

`PKQ_NANM_SAFE_FIGHT=1` 会强制回 15 个 0 的失败分支，给旧 fix20 客户端用；
正常 fix26 不需要。

### 4.3 `structDatas` 单位记录

`TK_NetStructFight::structDatas @0x1d9b334`：

```
u16 subtype（单位数；0=空军队，1 会打印 only one fighter）
per unit: u64 uid, u16 type, u8 level,
          u64 f1, u64 f2, u64 f3, u64 f4,
          u16 pos, u16 pos2, u8 camp, u8, u8,
          u32 harm, u64 extra
u32 actionCount
  == 0 -> 安全返回
  > 0  -> 变长 action 位流；字段不完整会崩在 p_actionComplete
```

### 4.4 动作流（可选，当前关闭）

`TK_SceneGame::LoadOneFight @0x1e44fec` 读 action 配置 `+0xdc` 的 type；
能通过的类型/ID：

```
type 0x0a -> id 10       type 0x2b5 -> id 693
type 0x117 -> id 279     type 0x2b7 -> id 695
type 0x1ae -> id 430     type 0x2d2 -> id 722
type 0x5f8 -> id 1528    type 0x2d3 -> id 723
type 0x5fc -> id 1532    type 0x640 -> id 1600
                         type 0x642 -> id 1602
```

- actionID=1 + 零 flags → `TK_SceneGame::tickAniamtion+144` 无限递归（栈溢出）；
- actionID=10 + flags1=0x01/0x09 + u16 12345 → 能播放、不崩，
  但结算伤害仍 0。**当前保持 actionCount=0**。

---

## 5. 下一轮任务

### 5.1 结算“造成伤害/剩余回合”（首选）

**本轮实测：世界BOSS 结算走 `createHulao`**（`initHulao`/`initWithReward`
都没有命中）。探针输出：

```
RESULT createHulao x1=0x4c387000 x2=0x0 x3=0x0 x4=0x5 x5=0x7568023095
SET [星级评价：3星（无任何精灵死亡）] in createHulao
SET [失败获得勇气值：10] in createHulao
SET [可以让自己变得更强！] in createHulao
...
LABELS [... "造成伤害:  0" ...]
```

注意：即使 `sc_nanm_fight` 首字节是 1，结算文案仍出现“失败获得勇气值：10”，
说明 `createHulao` 的胜负/结果类型不是由这个字节直接决定，或者 case 1 不是
“胜利”而是别的分支。下一轮先看 `createHulao @0x1361678` 的 x1..x5 和
`sc_nanm_fight` 的 case 分支，再动 `OnNanmFight` 尾部的 3 个 u32。

已准备好探针：

```bash
# 先按第 3 节到世界BOSS 面板
~/pkq-venv/bin/python -u tools/frida_result_probe.py
```

探针会：

1. hook `initHulao @0x1361220`、`createHulao @0x1361678`、
   `initWithReward @0x1361760`、`createWithReward @0x1361dd0`；
2. 打印每个函数的 `x1..x5`（`x4` 是 long，最可能是总伤害）；
3. 在结算函数执行期间 hook `CCLabelTTF::setString @0x1f4ab28`，
   打印字符串 + backtrace；
4. 找到 `TK_NodeNanMan` 并在渲染线程调用 `cs_nanm_fight`；
5. 9 秒后 dump 场景里所有 `CCLabelTTF` 文本。

判读：

- 先看 `RESULT` 行是哪个函数（大概率 `initHulao`）；
- 看 `x4`（long）和 `SET [...]` 的数值；
- 找到“造成伤害”标签的 setString 调用点和成员偏移；
- 把 `OnNanmFight` 尾部 3 个 u32 逐个改成不同值（如 111/222/333），
  重跑探针，看 `initHulao` 的哪个参数/标签变化；
- 确定映射后在 `OnNanmFight` 写真实值。

### 5.2 世界BOSS 自然挑战按钮

`OnNanmOpen` state=2 会崩：

```
TK_NodeNanMan::onResetWnd+3864
```

战斗阶段还缺排名/buff/挑战次数等字段。补齐 `sc_nanm_open` 后再启用 state=2；
当前 state=1 + 直接调用 `cs_nanm_fight`。

### 5.3 “队伍”阵型崩溃

点主城左下“队伍”：

```
PM_LayerFormationMain::RefreshCurrentLayer+3904  (空 vtable)
  <- onResetWnd <- init <- TK_LayerGerCommand::enterGerEquip
```

服务端 `cs_ger_lieu_pos_list 0x28D2` / `cs_ger_lieu_info_list 0x28DB`
目前是 1B/12B 的 generated stub；需要按
`TK_TeamData::sc_ger_lieu_pos_list_readList @0x1e7ec28` /
`sc_ger_lieu_info_list @0x1e7a158` 补完整列表。

---

## 6. 不要重复的判断

| 判断 | 实际 |
|---|---|
| fix21 行点击自动进加载场景 | 红包浮层/场景层级问题，未成 |
| fix22 启动场景直接换 loading | 过早，被登录/版本层盖回 |
| fix23/24 在 server list 挂 loading / 强制 initData | server list 层未加入运行场景，无 tick |
| fix25 `enterVersionLayer` 换 loading | QuickSDK 设备 ID 重试，函数根本没到 |
| actionID=1 零 flags 是 no-op | 栈溢出 |
| actionID=10 能改结算伤害 | 能播放，伤害仍 0 |
| `+0x48/+0x4c` 是绝对伤害 | 是 0..100 百分比，12345 会 SIGABRT |
| `+0x550/+0x558` 是结果伤害 | 只在构造函数清零 |
| 全局替换 libc `send` 做离线注入 | 会崩 gdbus；用 `PKQ_LOADING_SILENT` |
| `+0x188` 只写一次 | 实际在 `onServerMsgRecv` 逐条 +1；见 HANDOFF_M5 |

---

## 7. 关键地址（`libgame_fix20/26.so`）

```
# 结算
PM_LayerAllResult::initHulao          0x1361220
PM_LayerAllResult::createHulao        0x1361678
PM_LayerAllResult::initWithReward     0x1361760
PM_LayerAllResult::createWithReward   0x1361dd0
PM_LayerAllResult::showHarm           0x1363674
PM_LayerAllResult::showHarm2          0x1363c24  ← fix26 已改 ret
PM_LayerAllResult::initPve            0x135edc0
PM_LayerAllResult::initElite          0x135f684

# 战斗场景
TK_SceneGame::delayOver               0x1e46e28
TK_SceneGame::onAllover               0x1e46de0
TK_SceneGame::loadArmy                0x1e432c4
TK_SceneGame::tickAniamtion           0x1e45be8
TK_SceneGame::LoadOneFight            0x1e44fec

# 世界BOSS
TK_EventManager::sc_nanm_open         0x1c693d0
TK_NodeNanMan::cs_nanm_fight          0x1de7158
TK_NodeNanMan::sc_nanm_fight          0x1de92a4
TK_NodeNanMan::init                   0x1de769c
TK_NodeNanMan::onResetWnd             0x1de7fa0

# 通用战斗流
TK_NetStructFight::structDatas        0x1d9b334
TK_NetStructFight::sc_fight_request   0x1d9bcb4
TK_NetStructFight::p_actionComplete   0x1d9b148

# 动作/标签
TK_ActionData::getInstance            0x1c5b61c
TK_ActionData::getActionByID          0x1c57194
CCLabelTTF::setString                 0x1f4ab28
```

---

## 8. 工具

| 脚本 | 用途 |
|---|---|
| `tools/m5_launch.sh` | 一键进主城（默认 fix26，自动唤醒屏幕） |
| `tools/patch_client_loading.py --m6` | fix12 → fix26（allowShow、headFrame、CAS、showHarm2） |
| `tools/frida_result_probe.py` | **下一轮首选**：hook 结算函数 + setString + 自动打世界BOSS |
| `tools/frida_dump_labels.py` | 读当前场景所有 CCLabelTTF |
| `tools/frida_dump_scene.py` | 场景树/RTTI/位置 |
| `tools/frida_probe_loading_stage.py` | M5 加载 idx/recv 调试 |
| `tools/frida_record_requests.py` / `capture_all_replies.py` / `frida_offline_full.py` | M5 离线请求/应答工具链 |

---

## 9. 基线自检

```bash
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/vertical_slice.py 12384 vsi$RANDOM   # 需要另起 12384 服务端
```

当前最近提交：

```
3865e4c fix(m6): keep the fighter harm percentage at zero
adbe6ee fix(m6): keep the world-boss battle on actionCount=0
2a67bda docs(m6): record the first accepted battle action
de23814 fix(m6): keep the world-boss panel in the preparation phase
fc9647f feat(m6): finish the world-boss battle with a two-unit result
56654c6 feat(m5): add a one-command launch script
```

---

## 10. 一句话开工

> `bash tools/m5_launch.sh` → 点 继续/跳过引导/试炼/世界BOSS →
> 跑 `tools/frida_result_probe.py > /tmp/result_probe.log 2>&1` →
> 看 `createHulao` 的 x1..x5 和 `SET` 的 backtrace →
> 把 `OnNanmFight` 尾部 3 个 u32 和结算字段对上。
