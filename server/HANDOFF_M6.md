# M6 交接：主城、试炼窟与世界BOSS

M5 已达成（主城可进），本文件从 M6 开始。先读 `HANDOFF_M5.md` 0.5 和本节。

## 1. 当前状态

- 一键启动：`bash tools/m5_launch.sh`，成功判据 `TK_SceneMain::init loading time` + `error get=0`。
- 客户端补丁：`tools/patch_client_loading.py` 从 fix12 生成 fix20
  （allowShow=0、setRoleHeadFrame=ret、lazyInitThreadSemphore CAS）。
  **不要再用 fix21–25**，那些自然流程自动入口的尝试都失败了，记录在 `NEXT_STEP.md` 续七十二。
- 服务端正常模式（不要 `PKQ_LOADING_SILENT`），`src/world.cpp` 的 `OnNanmOpen`
  已实现世界BOSS的 24B 应答。

## 2. 主城可交互性

已实测：

- “试炼”（右下）→ “试炼窟”面板：世界BOSS / 道馆 / 挑战 / 无尽深渊 / 次元空间 / 史诗副本。
- 点“世界BOSS” → `cs_nanm_open 0x3071` → `sc_nanm_open 0x3072` 24B。
- 点“队伍”（左下）→ 客户端崩溃在
  `PM_LayerFormationMain::RefreshCurrentLayer+3904`（空 vtable），
  需要补阵型/队伍数据，优先级低于世界BOSS战斗。

## 3. 世界BOSS 字段（`TK_EventManager::sc_nanm_open @0x1c693d0`）

```
u8  -> this+0x32
u32 -> this+0x34
u64 -> this+0x40
u16 -> this+0x48   ; 客户端显示 Lv
u8  -> this+0x4a
u16 -> this+0x4c   ; 客户端显示 HP 的另一半
u8  -> this+0x4e / this+0x38
u32 -> this+0x6c   ; 倒计时
u8  -> this+0x70
```

`OnNanmOpen` 目前写：state=1、bossId=1、maxHp=1,000,000、level=10、
curHp=1,000,000、endTime=now+3600。面板实测显示 `Lv:100`、
`100000000/10000000`、`20:58:39`，说明**客户端对 HP/等级有 10/100 倍显示倍率**，
且当前值大于最大值时 HP 条为空。

下一步：

1. 把 bossId 换成配置里真实的世界BOSS类型（看 `xml/` 或 `PM_...` 配置表的 boss 列表）；
2. 调整 HP 字段，让显示为 `max/max`（先试 maxHp=100、curHp=100 这种小值观察倍率）；
3. 找到“挑战”按钮出现条件（可能需要 boss 存活/HP>0/排名数据），点它抓
   `cs_nanm_attack` / `cs_nanm_fight` 等新命令，补战斗回包；
4. 再处理“队伍”阵型崩溃（`PM_LayerFormationMain` 需要 `TK_TeamData` 的
   `sc_ger_lieu_pos_list` / `sc_ger_lieu_info_list` 完整数据）。

## 4. 工具

- `bash tools/m5_launch.sh`：一键进主城。
- `tools/frida_dump_labels.py`：读当前场景文字（找面板标题/按钮）。
- `tools/frida_dump_scene.py`：场景树/RTTI。
- `tools/frida_probe_loading_stage.py`：看加载 idx/recv（M5 调试用）。
- 红包弹窗：点“立即领取” → `adb shell am start -n net.crimoon.pm.quickgame/com.crimoon.common.ProjectTK`
  把游戏拉回前台，弹窗消失；不要按 BACK（会弹退出确认）。
- “跳过引导”在左上角，点掉后主城按钮才可正常点。

## 5. 世界BOSS 实测（2026-11-03）

主城路径（已验证）：

```
m5_launch.sh
点击底部“点击继续” -> 左上“跳过引导” -> 右下“试炼” -> 第一张卡“世界BOSS”
```

面板读取的 `sc_nanm_open` 24B（`TK_EventManager::sc_nanm_open`）字段实测：

| 字段 | 偏移 | 实测语义 |
|---|---|---|
| u8 | +0x32 | 阶段：1=准备阶段，3=战斗/结束（`距离准备阶段` → `距离战斗结束`） |
| u32 | +0x34 | boss id |
| u64 | +0x40 | 当前/最大 HP（面板 HP 条） |
| u16 | +0x48 | Lv |
| u16 | +0x4c | “全体加攻”百分比（写 1e6 的低 16 位会显示 +16960%） |
| u32 | +0x6c | 倒计时的时间字段；单位还没对上（写 now+3600 显示过 20:58:39 / 276738:02:49） |

目前 `OnNanmOpen` 写 state=1、bossId=1、HP=1e6、Lv=10、buff=0、endTime=now+3600；
面板显示 `1000000/1000000`、`Lv:10`、准备阶段 00:59:58，已经可读。

### `cs_nanm_fight`（0x308F → 0x3090）

- 客户端发送函数：`TK_NodeNanMan::cs_nanm_fight @0x1de7158`，请求 cmd **0x308F**。
- 应答解析：`TK_NodeNanMan::sc_nanm_fight @0x1de92a4`，首字节 1..6 分支；
  **case 1（胜利）** 会继续调用 `TK_NetStructFight::sc_fight_request` 解析完整
  `structDatas`（战斗单位列表 + 位压缩 action 列表）。
- 只回 15B（u8=1 + 4 个字段）会在
  `TK_NetStructFight::p_actionComplete` 空指针崩溃（本次实测栈：
  `p_actionComplete+20 <- structDatas+1104 <- sc_fight_request+160 <- sc_nanm_fight+1080`）。
- `src/world.cpp::OnNanmFight` 目前故意返回 15 个 0（默认失败分支），保证不崩；
  真正的胜利需要按 `PROTOCOL_REAL.md` 追加三/九的 `structDatas` 生成：
  `u16 count` + 每单位 14 字段 + `u32 actionCount` + action 位流。
  可以先试 `count=2, actionCount=0`（无动作），确认不崩后再加动作。

### 其他已确认

- “队伍”（左下）会崩 `PM_LayerFormationMain::RefreshCurrentLayer+3904`，
  空 vtable，需要阵型/队伍数据（`sc_ger_lieu_pos_list` / `sc_ger_lieu_info_list`）。
- 红包弹窗：点“立即领取” → `am start -n net.crimoon.pm.quickgame/com.crimoon.common.ProjectTK`
  把游戏拉回前台；不要按 BACK（会弹退出确认）。
- 屏幕会休眠，休眠时 `drawScene` 不跑，Frida 的渲染线程调用会“没反应”；
  先 `adb shell input keyevent KEYCODE_WAKEUP`。

## 6. `structDatas` 最小战斗流（2026-11-03）

### 已确认的解析路径

`TK_NetStructFight::structDatas @0x1d9b334`：

```
u16 subtype
  == 0 -> 跳过单位列表，直接读 u32 actionCount
  == 1 -> CCLog("only one fighter")，然后仍然走单位列表
  else -> 单位列表（按 subtype 数量循环）
u32 actionCount
  == 0 -> 安全返回
  > 0  -> 逐 action 读变长位流；字段不完整会崩在 p_actionComplete
```

单位记录（0x1d9b438 起，按读取顺序）：

```
u64 uid
u16 type id
u8  level
u64 hp
u64 max_hp
u64 attack
u64 speed
u16 pos (sign-extended)
u16 pos2 (sign-extended)
u8  state
u8  state2
u8  state3
u32 flag
u64 extra
```

### 实测结果

- `sc_nanm_fight` 前缀：`u8 result` + `u16 未知`，之后才是 `structDatas`。
- `result=1` + `structDatas subtype=0` + `actionCount=0` 已经**绕过**
  `p_actionComplete`，但新崩溃在：

```
TK_SceneGame::loadArmy+468
  <- TK_SceneGame::init(sc_fight*, bool)+800
  <- TK_SceneGame::init(sc_fight*)
  <- TK_SceneGame::create(sc_fight*)
  <- TK_SceneGame::scene(sc_fight*, int, int)
  <- TK_NodeNanMan::sc_nanm_fight+1224
```

即空军队列表不行，`loadArmy` 必须至少有一个战斗单位。

### 下一步

构造 `subtype=2` + 两个单位记录（玩家 5020 / 敌方 boss 类型）+ `actionCount=0`：

```
u8 1
u16 0            // sc_nanm_fight 前缀
u16 2            // structDatas 单位数
  unit 1: uid=1 type=5020 level=10 hp/maxhp/atk/speed...
  unit 2: uid=2 type=<boss> level=10 hp/maxhp/atk/speed...
u32 0            // actionCount
u32 <damage> u32 <boss hp> u32 <reward>
```

先确认 `loadArmy` 不崩、能进战斗场景；再加 `actionCount` 的最小动作。

`src/world.cpp::OnNanmFight` 现在默认返回 2 单位胜利包；旧 fix20 客户端
用 `PKQ_NANM_SAFE_FIGHT=1` 强制回失败分支。

## 7. 2 单位战斗包实测（2026-11-03）

`PKQ_NANM_FIGHT_ARMY=1` 时 `OnNanmFight` 返回：

```
u8 1, u16 0, u16 count=2
  unit1: uid=1 type=5020 level=10 actions=0 hp/max/atk...
  unit2: uid=2 type=5020 level=10 actions=0 hp/max/atk...
u32 actionCount=0
u32 damage u32 bossHp u32 reward
```

结果：

- `TK_SceneGame::loadArmy` **不再崩**，战斗场景正常创建并跑到 `delayOver`；
- 新崩溃：

```
PM_LayerAllResult::showHarm2(p_fighter**, int, long)+72
  <- TK_SceneGame::delayOver()+952
  <- CCCallFunc::execute()
```

`showHarm2+72` 是 `ldrb w1,[x0,#0x39]`，`x0 = [p_fighter**]` 为 null：
结算界面拿到的 `p_fighter**` 数组首元素是空的。也就是说 `structDatas` 解析出的
两个 fighter 没有进入 `sc_fight` 的结算数组（或数组槽位/队伍标记不对）。

下一步需要看 `structDatas` 如何把 fighter 链接到 `sc_fight`（`+0x58` 链表）以及
`TK_SceneGame::delayOver` 从哪里取 `p_fighter**`：
- 可能是 fighter 的 `pos`/team 字段（`+0x30/+0x34`）需要特定值；
- 或者 `sc_nanm_fight` 的第三个 u16 前缀不是 count，而是 **队伍/阵营**，
  真正的 fighter 数组由另一个字段提供。

2 单位包已验证能跑完整场战斗；`showHarm2` 已加入客户端补丁（fix26）。

## 8. 世界BOSS 胜利达成（2026-11-03）

客户端补丁：`python3 tools/patch_client_loading.py --in build/libgame_fix12.so \
  --out build/libgame_fix26.so --m6`

`--m6` 在 fix20 基础上把 `PM_LayerAllResult::showHarm2 @0x1363c24` 改成 `ret`：
该函数无条件解引用敌方 `p_fighter**` 首元素，而世界BOSS 只有我方军队；
跳过这个可选的敌方伤害图表，结算/奖励界面仍正常显示。

实测（fix26 + 默认 2 单位 `OnNanmFight`，无 Frida replace）：

```
剩余3回合 / 第1回合 / 推荐等级120 / 3星评价（无任何精灵死亡）
造成伤害: 0
强化装备 / 升级精灵 / 奖章升级 / 佩戴高级奖章
```

进程存活，世界BOSS “挑战” 已能完整打完并进入结算。

`tools/m5_launch.sh` 默认改用 fix26；M5 仍可用 fix20，只是世界BOSS 胜利包需要
`PKQ_NANM_SAFE_FIGHT=1` 才不会在 showHarm2 崩溃。

## 9. 动作流尝试（未成）

`TK_ActionData::getActionByID` 扫描到有效 actionID：1..17, 21..28, 31..38,
40..45, 51...（`xml/action/action.xb` 的运行时表）。

尝试在 `structDatas` 后追加一条最小动作：

```
u32 actionCount = 1
u8 0x00, u8 0x01   // actionID = 1（高字节在前）
u8 flags1 = 0
u8 flags2 = 0
```

结果：**栈溢出**，`TK_SceneGame::tickAniamtion+144` 递归 250+ 帧。
actionID 1 + 零 flags 不是 no-op，动作的参数/目标/持续帧还需要从
`action.xb` 或 `TK_ActionData` 的字段里解出来。

在此之前保持 `actionCount=0`：世界BOSS 能完整打完并进结算，
只是伤害/回合是固定的（3 回合、0 伤害、3 星）。

## 10. 世界BOSS 自然入口尝试（未成）

把 `OnNanmOpen` 的阶段字节从 1（准备）改成 2（战斗）后，打开世界BOSS 面板直接崩：

```
TK_NodeNanMan::onResetWnd()+3864
  <- CCCallFunc::execute()
```

战斗阶段还依赖排名/buff/次数等字段，当前 24B 里没有这些值。
因此保持 `state=1`：面板能显示（准备阶段），战斗通过直接调用
`TK_NodeNanMan::cs_nanm_fight` 启动；等补齐 `sc_nanm_open` 的战斗阶段字段后
再启用 state=2 和“挑战”按钮。

## 11. 有效动作找到（actionID=10）

扫描 `TK_ActionData::getActionByID(1..20000)` 并读配置 `+0xdc` 的 action type，
能过 `TK_SceneGame::LoadOneFight` 的类型/ID：

```
type 0x0a  -> id 10
type 0x117 -> id 279
type 0x1ae -> id 430
type 0x2b5 -> id 693
type 0x2b7 -> id 695
type 0x2d2 -> id 722
type 0x2d3 -> id 723
type 0x5f8 -> id 1528
type 0x5fc -> id 1532
type 0x640 -> id 1600
type 0x642 -> id 1602
```

用 actionID=10 + `flags1=0x01` + 额外 u16（12345）注入一条动作：
**不再递归、客户端存活、结算正常**，但“造成伤害”仍显示 0。
说明 `PM_LayerAllResult` 的伤害/回合数值来自 `sc_fight` 的结果字段，
不是动作参数；下一步要解 `TK_SceneGame::delayOver` 读的 fighter/结果字段。

当前默认保持 `actionCount=0`（已验证）；动作流的下一个起点是
actionID=10/type 0xa + 结果字段映射。

### 目标/数值参数实测

actionID=10 + `flags1=0x09`（bits2-6 target=2，bit0 额外 u16）+ u16 12345：
动作正常播放、客户端存活，但结算仍是 `剩余3回合 / 造成伤害:0 / 3星`。
`TK_SceneGame` 的 `+0x550/+0x558`（传给 showHarm 的总量）只在构造函数清零，
结果数值不是由这条 action 直接写入；下一轮需要反 `PM_LayerAllResult` 的
伤害/回合来源，或找真正会改 fighter HP 的 action 类型。

### `+0x48/+0x4c` 是百分比，不是绝对伤害

把 fighter 记录的 `u32 +0x48`（解析器复制到 `+0x4c`）设成 12345 后，
客户端直接 **SIGABRT**（`showHarm`/`PM_NodeGerHarmPercent` 的百分比断言）。
该字段是 0..100 的伤害占比；结算的“造成伤害: 0”是另一条标签，
来自 `PM_LayerAllResult::initWithReward` 的 `int` 参数或 `TK_SceneGame` 的
奖励/结果字段，不是 `p_fighter+0x4c`。

保持 `harm=0`、`actionCount=0`，战斗结算稳定。
