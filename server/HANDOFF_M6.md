# M6 交接：主城 → 试炼窟 → 世界BOSS

> **已归档里程碑（M6）**：该阶段已收口，本文件不再更新。
> 入口是 `HANDOFF.md`；现状是 `HANDOFF_NEXT.md`。
> 仍然值得查的：§6「不要重复的判断」、地址表、崩溃根因。

> 给下一个会话的自包含提示词。M5 已完成；M6 已打通
> “世界BOSS → 战斗 → 结算”，结算的 `造成伤害` 已由服务端 payload 控制。
> 下一轮从“动作流”继续，**先跑现成探针**，不要重新猜。

---

## 1. 目标与当前状态

- 里程碑：M1✓ M2✓ M3✓ M4✓ M5✓ **M6✓**（收尾见 `HANDOFF_NEXT.md` §1/§5）。
- 已验证：
  - `bash tools/m5_launch.sh` 一键进主城（`M5 PASS`，`TK_SceneMain::init`）；
  - 主城 → 试炼 → 试炼窟 → 世界BOSS 面板；
  - `cs_nanm_fight 0x308F` → 3 单位 `structDatas` → 战斗 → 结算；
  - fix26 跳过 `showHarm2` 后，结算界面稳定、进程存活；
  - fix27 把 `onResetWnd` 的 state2 分支指向 state3 分支，面板直接出“挑战”；
  - 结算显示 `胜利 / 造成伤害: 123.45千 / 金币1.00千 / 徽章2000`。
- 本轮结论（详见 4.5）：
  - `createHulao` 的伤害参数 = `TK_SceneGame+0x5a0`，由 `loadArmy` 累加
    怪物槽位的 `p_fighter+0x10`（HP）、`onMainOver` 再减去敌方格位的同一字段；
  - 尾部的 3 个 u32 **不是**伤害：依次是 `TK_NodeNanMan+0x64`、金币、徽章；
  - 结算层不显示回合；“剩余3回合/第1回合”是战斗场景的静态/天气文本。
- 世界BOSS 面板（详见 5.2）：
  - state=2 的 SIGSEGV 已修：根因是 `bossId` 不是合法 ger 类型；
  - 面板现在显示 Boss 卡、`0/1.00百万`、`累计伤害`、`全体加攻`、
    **挑战按钮 + 自动挑战 + 当前排名**；
  - **自然挑战已打通**：主城 → 试炼 → 试炼窟 → 世界BOSS → 点“挑战” →
    `cs_nanm_fight` → 战斗 → 结算（胜利 / 造成伤害 123.45千 / 金币1千 /
    徽章2000），全程不用 Frida。客户端为此打了 fix27（见 5.2）；
  - **累计伤害/血条已接通**：`0x3084` 带 `u64` 推送，真机 `123.45千` →
    `246.91千` 连打累加，血条同步；结算点「确定」回到面板，可连打（见 5.2）。
- 队伍界面（详见 5.3）：
  - 已修：`sc_ger_info`/`sc_ger_detail` 多一个字节导致 GerManager 为空；
  - 已修：神器等级 0 让 `objectAtIndex(-1)` 崩溃；
  - 已修：`fightPower` 的 u128 高低位写反（现在显示 `2.11千`）；
  - 已修：`cs_ger_lieu_pos_list`/`cs_ger_lieu_info_list` 的畸形 stub；
  - 现在“队伍”能正常打开（卡片、属性、符文页签）。
- 布阵界面（详见 5.3）：
  - 已修：`cs_formationequip_effect`（0x46BC）阵型 id 为 0 导致查表 NULL；
  - 已修：5 个特效 id 必须都在 manager map 里，否则越界读；
  - 现在“布阵”显示队形、战斗力、8 个槽位、超天火阵 4 个特效；
  - 效果 1 已按 active=1 + `{10,1}` 参数显示 `全体精灵破甲+10`；
  - 阵型宝石已打通（详见 5.3 末）：`有效星级: 1`、效果 1 进度 `1/4`，
    宝石 `3105` 在“背包 → 神器 → 技能宝石”里显示 ×1，队伍/背包都不崩。
- 未完成：
  1. 结算的**逐单位伤害排名**：已确认客户端不跑战斗模拟、不改 HP（见 5.1），
     所以靠服务端线字段做不到；要么打客户端补丁让它显示下发的数字，要么改
     用 `sc_nanm_last_info_win` 的“战报”面板；
  2. 世界BOSS 的**战报**（`sc_nanm_last_info_win` 0x307d）与**领奖**（state 4）
     还没发；`sc_nanm_hp_sync`（0x3084）已接通。
- 服务端当前默认：3 单位胜利包（玩家 + 怪物 + 影子单位）、`actionCount=0`、
  `harm=0`，`sc_nanm_open` 恒定 state=2，**无 env**。
- 客户端当前：`fix27`（fix26 + `onResetWnd` 的 state2→state3 分支重定向），
  md5 `64e87d88f2ceff93a39505c58d798c50`。

---

## 2. 环境（每次开工）

```bash
cd ~/pi-cwd/20261023/pkq/server
export PATH="$HOME/android-sdk/platform-tools:$PATH"

# 模拟器（必须 swiftshader；Metal 会黑屏）
$HOME/android-sdk/emulator/emulator -avd pkq -gpu swiftshader_indirect \
    -no-snapshot-save -no-audio &

# 模拟器会偶发直接退出（qemu 进程消失），表现为 adb "no devices"、
# m5_launch 卡在 adb wait-for-device。重新跑上面这条，等
# `adb shell getprop sys.boot_completed` 为 1 再执行 m5_launch。

# 服务端（正常模式，不要加 PKQ_LOADING_SILENT）
./build/pkq-server --port 12381 --http-ports 80,11010,12380 \
    --advertise-ip 127.0.0.1 --db data/pkq.db > /tmp/pkq_srv.log 2>&1 &
```

客户端补丁 / 设备环境：

```bash
# fix27 = fix20 + showHarm2 空实现 + onResetWnd 的 state2→state3 分支重定向
python3 tools/patch_client_loading.py --in build/libgame_fix12.so \
    --out build/libgame_fix27.so --m6 --m6b
LOCAL_SO=build/libgame_fix27.so bash tools/restart_env.sh
```

`m5_launch.sh` 默认就是 fix27，会自动校验/推送 so、启服务端、冷启动、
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
u8  -> +0x32   阶段：1=准备倒计时，2=战斗前倒计时，3=战斗中，4=领奖倒计时
u32 -> +0x34   boss 的 ger 类型 id（必须是 xml/general 里的 gertypeid）
u64 -> +0x40   HP（面板 HP 条）
u16 -> +0x48   Lv
u8  -> +0x4a   客户端存成 bool（==1）；2 阶段里控制“已参战”UI
u16 -> +0x4c   “全体加攻”百分比（不是 HP；写 16960 会显示 +16960%）
u8  -> +0x4e / +0x38   客户端存成 100/0 与 bool
u32 -> +0x6c   倒计时结束时间（与客户端 serverTime 比较）
u8  -> +0x70   子状态（4 阶段里 ==3 会切到领奖 UI）
```

各阶段的倒计时文案（`tickCountToStart @0x1de7cd8`）：

| state | 文案 |
|---|---|
| 1 | 距离准备阶段还剩 |
| 2 | 距离战斗阶段还剩 |
| 3 | 距离战斗结束还剩 |
| 4 | 距离领奖结束还剩 |

`World::OnNanmOpen` 现在写：state=2、bossId=5020、HP=1,000,000、Lv=10、
buff=0、endTime=now+3600。面板显示 `1000000/1000000`、`Lv:10`、Boss 卡和
`距离战斗阶段还剩 00:59:xx`。

### 4.2 `cs_nanm_fight`（`0x308F → 0x3090`）

`TK_NodeNanMan::cs_nanm_fight @0x1de7158` 发送；`sc_nanm_fight @0x1de92a4`
按首字节 1..6 分支。首字节 1（胜利）会进入
`TK_NetStructFight::sc_fight_request` → `structDatas`。

当前 `World::OnNanmFight` 的 3 单位胜利包：

```
u8  1                  ; result = win
u16 0                  ; sc_nanm_fight 前缀
u16 3                  ; structDatas 单位数

unit 1（玩家）: slot=1，hp=1,000,000
  u64 uid=1
  u16 type=5020
  u8  slot=1
  u64 hp=1000000
  u64 hpMax=1000000
  u64 atk=1000
  u64 speed=100
  u16 pos=1
  u16 pos2=1
  u8  camp=0
  u8  0 / u8 0
  u32 harm=0           ; +0x48：0..100 百分比（12345 会 SIGABRT）
  u64 extra=0

unit 2（世界BOSS / 怪物槽）: slot=0xFF(-1)，hp=kDamageDealt
unit 3（影子单位）:          slot=0xFF(-1)，hp=0，pos=0xFFFE

u32 0                  ; actionCount = 0
u8  1                  ; sc_fight+0x19：win（0=lose，1=win）
u32 500000             ; TK_NodeNanMan+0x64
u32 1000               ; setReward arg1 → createHulao a1 → 金币
u32 2000               ; setReward arg2 → createHulao a2 → 徽章
```

`PKQ_NANM_SAFE_FIGHT=1` 会强制回 15 个 0 的失败分支，给旧 fix20 客户端用；
正常 fix27 不需要。

> 关键：`structDatas` 在 `actionCount` 之后**还会读 1 个 u8**（win）。
> 旧包少了这个字节，客户端把下一个 u32 的最高字节当成 win，
> 所以即使 result=1 也一直走 `lose`（“失败获得勇气值：10”）。

### 4.3 `structDatas` 单位记录

`TK_NetStructFight::structDatas @0x1d9b334`：

```
u16 count（0 = 空军队；1 会打印 only one fighter）
per unit（0x60 字节）:
  u64 0x00 uid
  u16 0x08 type
  u8  0x0c slot（见下）
  u64 0x10 hp         ← loadArmy 求和/onMainOver 减去的伤害来源
  u64 0x18 hpMax
  u64 0x20 atk
  u64 0x28 speed
  u16 0x30 pos（客户端 sign-extend 成 i32；负数是敌方）
  u16 0x34 pos2
  u8  0x38 camp
  u8  0x3a / 0x3b
  u32 0x48 harm（==1 时客户端归零）
  u64 0x40 extra
u32 actionCount
  == 0 -> 跳过动作流
  > 0  -> 变长 action 位流；字段不完整会崩在 p_actionComplete
u8 win（写入 sc_fight+0x19）
```

`slot` 决定 `TK_SceneGame::loadArmy` 把单位放进哪个容器：

| slot | 容器 | 是否累加伤害 |
|---|---|---|
| `<= 0` | 怪物槽，节点索引 `abs(slot)-1`（`-1` → 0） | 是（`scene+0x5a0 += hp`） |
| `1..10` | 玩家槽（`scene+0x760+(slot-1)*8`） | 否 |
| `> 10` | 敌方格位（`scene+0x748+slot*8`） | 否，但 `onMainOver` 会减 |

> 以前两个单位都写 `slot=10`，都进了玩家容器，敌方为空，战斗一开始就结束。
> 世界BOSS 用 `slot=0xFF`（-1）。`slot=0` 会产生索引 -1 的越界写，
> `slot=-10`（索引 9）会写到 `scene+0x4198` 并空指针崩溃，别用。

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

### 4.5 结算 `PM_LayerAllResult::createHulao` 的参数来源（本轮核心）

`createHulao(int a1, int a2, char a3, long a4, signed char a5)` 是静态工厂，
唯一调用点是 `TK_SceneGame::delayOver @0x1e47470`（战斗类型 4/5 分支）：

```
a1 = [scene+0x4198]     ← TK_SceneGame::setReward(w1, w2) 的第一个参数
                          → initHulao 里 TK_NodeItem(20007).setNum → 金币
a2 = [scene+0x419c]     ← setReward 的第二个参数 → item 20006 → 徽章
a3 = [sc_fight+0x19]    ← structDatas 末尾的 u8，1 = "win" 动画，0 = "lose"
a4 = [scene+0x5a0]      ← 伤害（long），initHulao 格式化进 "造成伤害: %s"
a5 = [sc_fight+0x1c]    ← 战斗类型（南蛮 = 5）
```

`scene+0x5a0` 的写入点只有三处：

1. `TK_SceneGame::loadArmy`（`0x1e43a04`）：对每个**怪物槽位**
   `+0x5a0 += p_fighter+0x10`（HP）；
2. `TK_SceneGame::onMainOver`（`0x1e458d8`）：遍历 18 个格位，对敌方格位
   `+0x5a0 -= p_fighter+0x10`；
3. 构造函数清零。

所以客户端算的是

```
造成伤害 = Σ(怪物初始 HP) - Σ(战斗结束时的 HP)
```

`actionCount=0` 时没人改 HP，两项相等 → 结算恒为 0。本轮用一个
**同 slot 的影子单位**（hp=0）把该格位的节点覆盖掉：求和保留了真伤害，
减法看到 0，于是 `createHulao(a4)` 拿到真实数值。若要显示逐单位排名，
还是得回放真实动作流。

`sc_nanm_fight` 在 `structDatas` 之后读的 3 个 u32 与伤害无关：

```
u32 #1 -> TK_NodeNanMan+0x64
u32 #2 -> setReward arg1（金币）
u32 #3 -> setReward arg2（徽章）
```

回合数：`displayWeatherRound @0x1e42548` 用 `scene+0x434c` 刷
`"剩余%d回合"`，但该字段初始为 0（只有 `changeWeatherTurnNum` 递减），
界面上的 `剩余3回合` 是 `gui_battle_team.ccbi` 里的静态文本；
`第1回合` 同理（`changeTurnNum` 只在有动作时改成 `第%d回合`）。
结算层本身不显示回合，不需要服务端字段。

## 5. 下一轮任务

### 5.1 动作流（唯一剩下的“真实数值”来源）

**动作记录线格式（已逆，`TK_NetStructFight::structDatas` 的 action 循环
`0x1d9b6a8`）**。`actionCount` 之后，每条动作依次是：

```
u8  id_lo, u8 id_hi          ; actionID = (hi<<8)|lo → TK_ActionData::getActionByID
u8  c
    target = sxtb( ((c>>2)&0x1f) * (c>>7 ? -1 : 1) )   -> p_action+0x00
    flag_u16 = c & 1         ; 置位则多读 1 个 u16
    flag_u8  = c & 2         ; 置位则多读 1 个 u8
u8  d
    n28 = d & 0x7            ; 置位则多读 n28 个字节，按大端累加进 +0x28
    n20 = (d>>3) & 0x7       ; 置位则多读 n20 个字节，按大端累加进 +0x20
    blk = d >> 6             ; 1 或 2：给 +0x10 那 8 字节打标记/读长度+字节
[flag_u8  ? u8  -> +0x19]
[flag_u16 ? u16 -> +0x30]
[blk      ? +0x10 的字节块]
[n20      ? n20 字节 -> +0x20]
[n28      ? n28 字节 -> +0x28]
```

`+0x20` / `+0x28` 是**变长整数**（读 n 字节，`acc = acc<<8 | byte`），不是
定长 u64；`+0x00` 是目标格位（5 位有符号，负数=敌方）。`+0x08` 是
`getActionByID` 得到的配置指针，真正的效果在 `tickAniamtion` 里按配置
（`+0xdc` 的 type → id）执行，所以“能播放但不改 HP”只说明配置里的伤害
分支没被走到，不是格式不对。

`p_actionComplete @0x1d9b148` 把这 0x40 字节原样拷进链表节点，并在
`+0x38` 串起来（`complete64BitCode` 管变长解码）。

**结论：客户端根本不会因为动作流改 HP（本轮已验证到底）**

- `xml/action` 表只有**演出**（`actionName` 动画、`effectName` ccb），没有
  伤害数值列；`PM_ActionLogicManger`（`getInstance 0x119ea90`）用两张 map
  做逻辑分发：管理器的 `+0x48` 是 `map<u32, vector<string>>`（key = 动作
  配置 `+0xdc`），`+0x20` 是 `map<string, PM_ActionLogicBase*>`；
  `onLoadOneFight @0x1197278` 按 `config+0xdc` 查表，再对每个逻辑名调
  `vtable[0x10](logic, node, p_action)`。
- 名字里看起来会改血的三类逻辑**全是空 stub**（只有 `ret 0`）：
  `PM_ActionLogicChangeCommonHpAndProHp`（actionID 1101）、
  `PM_ActionLogicChangeMaxHPAndProHp`（1103）、
  `PM_ActionLogicChangeAllHPAndProHP`（1439）。
- 唯一非空的伤害相关逻辑 `PM_ActionLogicRealHarm`（actionID 924，
  `onActionPlay @0x1192c18`）只弹一个随机位置的伤害飘字，不碰 HP 判定。
- `PM_NodeFightProcessBar::checkmoves @0x1a02c68` 只读配置的
  `+0xdc/+0x108/+0xd8`（`+0xd8` 是 float 数组下标）和 `p_action` 的
  `+0x00/+0x30/+0x38`，是行动条计时，不是伤害。
- `TK_NodeShow::startAction @0x1df6ee0` 把 `p_action` 的
  `+0x10/+0x18/+0x30` 与 `+0x20/+0x28` 抄进节点（飘字/演出用），
  也不写 `p_fighter+0x10`(hp)。

所以 `scene+0x5a0`（造成伤害）只能是 `loadArmy` 求和 / `onMainOver` 相减
的结果，逐单位数字必须由 fighter 记录本身给出。

**结算排名也不是网络包给的**：

- `TK_NodeNanMan::sc_nanm_rank_sync @0x1de68fc` **一个字节都不读**
  SerBuffer，只用 `TK_TextMgr` + `sprintf` 重新格式化 `当前排名:%d`。
- 结算行是 `PM_LayerAllResult::showHarm(p_fighter** list, int count,
  long damage) @0x1363674` → 每行 `PM_NodeGerHarmPercent::create(f, l, i)`；
  `showHarm` 开头还会把**第一个** fighter 的 `+0x4c` 抄进 `+0x48`，
  而 `+0x4c` 不是线字段（线上只写 `+0x48` 那个 u32），所以那栏百分比
  恒为 0。
- `PM_NodeGerHarmPercent::init @0x1a3f0b8` 从 `f+0x8`(type) / `f+0x38`(camp)
  / `f+0x48` 取卡面，行内数字与条来自 `l` 与 fighter 自身。

**因此“结算逐单位伤害排名”这个 M6 目标，靠现有客户端 + 服务端线字段做不到**：
客户端是纯演出层，既不跑战斗模拟也不扣血。可选的三条路：

1. 客户端补丁：把行内数字改成读服务端下发的字段（例如复用 `+0x20/+0x28`
   那条链路，或直接改 `PM_NodeGerHarmPercent::init` 取字段），副作用是
   `我方伤害排名` 变成“服务端说什么就是什么”；
2. 换目标：世界BOSS 的排名展示改用 `sc_nanm_last_info_win`（0x1de70d0）
   那套“战报”面板，它天然是服务端下发；
3. 放弃逐单位排名，只保留已经真实的 `造成伤害`（`scene+0x5a0`）。

### 5.2 世界BOSS 自然挑战（已打通，客户端 fix27）

**state=2 的 SIGSEGV** 根因不是“缺排名/buff 字段”，而是 `bossId` 不是合法
ger 类型：

```
TK_NodeNanMan::onResetWnd+3864  (0x1de8eb8)
  getGerTempleteByID(nanm+0x34)  -> null (log "ID:%d ger not exist.")
  ldr x0,[x20]                   -> SIGSEGV
```

把 `+0x34` 改成 `5020`（`xml/general` 里存在）后不再崩。

**`onResetWnd` 的 state 分支**（`0x1de7fa0`，虚表槽 `+0x428`）：

| state | 分支 | 内容 |
|---|---|---|
| 3 | `0x1de8380` | Boss 卡 + `累计伤害` + **`+0x208` 挑战面板** + `+0x238` 自动挑战（`TK_RoleData+0xbc > 2` 才 show）+ `当前排名` |
| 4 | `0x1de8b8c` | 领奖 |
| 1 | `0x1de8b44` | 准备 |
| 2 | `0x1de8e20` | Boss 卡 + `距离战斗阶段还剩`（hide `+0x3c8`，show `+0x368`/`+0x3a8`） |
| 其它 | 默认 | show `+0x1f8`，其余全部 hide |

**唯一真正的阻塞**：面板只在**创建时**跑一次 `onResetWnd`（`init` → 约 50ms
后一次，`TK_LayerWindow::onEnter` 之后），之后 `sc_nanm_open` 只往 state
对象写字段，不会重绘。而“数据变更后重绘”的触发点并不存在：

- `TK_EventManager::sc_nanm_open @0x1c693d0` 全程只有字段 setter，函数尾部
  是栈保护 + `ret`，没有任何回调/通知；
- `tickCountToStart @0x1de7cd8` 倒计时归零只做 `showMessage` +
  重新发 `cs_nanm_open` + `unschedule`，不重绘；
- 关面板/重开面板（节点被缓存）不会重跑 `onResetWnd`。

**结论**：服务器回 **state=3 会让 `onResetWnd` 完全不跑**（两次实测：面板停在
原始 CCB，只显示转圈 + `Lv:100` / `10000000/10000000` 这类 CCB 默认值，
`+0x208` 不可见）。所以不能靠“服务端直接报战斗中”拿到按钮。

**fix27 的做法**：把 `onResetWnd` 里 state=2 的分支目标指向 state=3 的分支：

```
0x1de8100  b.eq 0x1de8e20  (0x54006900)
        -> b.eq 0x1de8380  (0x54001400)
```

服务端继续报 state=2（`距离战斗阶段还剩` 文案保持准备期），面板按战斗中
UI 渲染，于是“挑战”按钮自然出现且可点。副作用只有文案：
面板上是 `距离战斗阶段还剩`，但下面已经是挑战面板。

**实测（fix27，全程无 Frida）**：

```
主城 → 试炼 → 试炼窟 → 世界BOSS
面板：Lv:10 / 0/1.00百万 / 累计伤害:0 0.00% / 全体加攻+0% / 未鼓舞
      挑战按钮 + 自动挑战 + 当前排名:0
点“挑战” → cs_nanm_fight 0x308F → 208B 胜利包 → 战斗 → 结算
结算：胜利 / 我方伤害排名 妙蛙种子 0 (0%) / 造成伤害 123.45千 /
      金币 1.00千 / 徽章 2000
```

`+0x2f0`（自动挑战）与 `+0x360` 置 1 时客户端会自己发 `cs_nanm_fight`
（`onAutoBattleClick` 只置标志），所以自动挑战不需要服务端额外配合。

**战报面板（0x307D）的格子映射：已解开（真机三条探针）**

在试炼窟点世界BOSS 卡，正常会打开 `TK_NodeNanMan` 面板。**曾经**观察到同一次
点击变成 `cs_nanm_open`(0x3071) 紧跟 `cs_nanm_close`(0x3074) + 弹出
`TK_NodeHuLaoPreReport`（标题「战报」，两个页签 `当前战报` / `前回战报`），
一度被当成客户端死胡同；根因是服务端在 `cs_nanm_open` 之后多推了一帧
**`0x3082`**：

- `TK_NodeNanMan::sc_nanm_cur_info @0x1de6184` = `TK_Message::removeALLMessage()`
  → `TK_NodeHuLaoPreReport::create(2, false)` → `addChild`，既清场又盖战报窗；
- 真正的「当前排名」是 **`0x308B`**（`TK_EventManager::sc_nanm_rank_sync
  @0x1c6a354` 读一个 `u16` 写进 `TK_RoleData+0x60`，节点侧
  `sc_nanm_rank_sync @0x1de68fc` 只负责重刷 label）。

改用 0x308B 后面板稳定：`Lv:10 / 992/1.00百万 / 全体加攻+0% / 未鼓舞 /
挑战 / 自动挑战 / 当前排名`，点「挑战」→ 结算 `造成伤害: 992` → 确定回面板
（血条 `992 → 1.98千`）。面板的 `战报` 按钮 = `cs_nanm_last_info`(0x307B)，
state≠3 时客户端会先 `showMessage` 提示再发。

`前回战报` 页签（点它会发 `cs_nanm_last_info` 0x307B）才是 0x307D 的消费者，
`当前战报` 只显示 boss 卡 + 「战斗还未开始」，不吃这条帧。格子映射用
`PKQ_NANM_REPORT_DEMO=1` 发三条假行（`<本角色>`/AAA/ZZZ，伤害
123456/654321/1）量出来：

| 帧里的位置 | 渲染到 |
|---|---|
| harm 列表第 0 条 | `最后一击` 行 |
| harm 列表第 1 条 | `贡献第一` |
| harm 列表第 2 条 | `贡献第二`（依此类推，共 10 格）|
| 每个 harm | `总伤害:N（percent）`，percent = harm / `bossMaxHp` |
| lucky 名字列表 | `幸运奖` 行（表格被裁在框里，第 11 行以后看不到）|

客户端**不排序也不去重**，顺序就是帧里的顺序——所以服务端必须自己排好：
`最后一击` 放最近出手的角色，后面按累计伤害降序补 `贡献第一..第十`。

**世界BOSS 面板数字（累计伤害/血条）：已接通（真机验证）**

HP 那行是 `"%lld/%lld"`，左值累计伤害、右值最大 HP，两者都在 state 对象里
（和 `sc_nanm_open` 写的同一个）：

| 字段 | 写入者 | 证据 |
|---|---|---|
| `+0x40` max HP | `TK_EventManager::sc_nanm_open`（0x3072） | |
| `+0x50` 累计伤害 | **`TK_EventManager::sc_nanm_hp_sync`（0x3084）读一个 `u64` 后写** | `0x1c6a2f0 ReadUINT64` → `0x1c6a310 str x1,[x20,#0x50]` |
| `+0x58` / `+0x60` / `+0x64` | `sc_nanm_init_state`（0x3073） | |

关键：**`0x3084` 有两个订阅者**，EventManager 在前、节点在后：

1. `TK_EventManager::sc_nanm_hp_sync @0x1c6a2b8` —— 读 `u64`，写 `+0x50`；
2. `TK_NodeNanMan::sc_nanm_hp_sync @0x1de6ac0` —— **不读 buffer**，只把
   `+0x50/+0x40` 用 `"%lld/%lld"` 塞进 `nanm+0x258`，再把血条 progress
   设成 `+0x50*100/+0x40`。

所以 `0x3084` 必须**带 u64 数据**：空包会让 EventManager 的 `ReadUINT64`
失败、把栈残值写进 `+0x50`，渲染成 `485.45十亿/1.00百万`。

**纠错（上一版结论作废）**：不是「`0x3073` 没生效」。Frida 抓 STORE 证明
`sc_nanm_init_state` 确实执行、确实写入了 `4242`（store 在 `0x1c696dc`），
但**同一次派发里后到的 `0x3084` 空包**又把它盖掉了。结论：`0x3073` 可以不发，
`+0x50` 的正主就是 `0x3084`。

实现（`src/world.cpp`）：`OnNanmFight` 里把战斗引擎算出的伤害加进
`nanm_ranks_[role_id]`，`OnNanmOpen` 应答后 push `0x3084`（payload = `u64` 累计伤害）。
打完一场客户端会自己再发一次 `cs_nanm_open`，所以连打时数字自动刷新，不用重启。

伤害不再是写死的：`OnNanmFight` 用 `ResolveBattle`（队伍第一只精灵 vs
`kNanmBossLevel` 的 boss）算出“我方命中总和”，同一个数既写进结算包的怪物 HP
（就是结算界面那个“造成伤害”），也加进排行榜。种子 = `role_id << 32 | 打架次数`，
所以同一角色的第 N 场伤害是确定的。

**真机结果**（旧版写死值时代的图，数字仍成立）：面板 `123.45千/1.00百万` →
再打一场 `246.91千/1.00百万`，血条按比例变色增长；
`tools/vertical_slice.py` 增加第 14–16 步做断言（`0x3084=yes total>0`，
且面板/战报/排名三处必须是同一个数）。

坑：`0x3073` 还有第二个订阅者
`TK_NodeHuLaoPreReport::onServerMsgRecv @0x1dc02c8`（战报节点，先读一个 `u8`
前缀再分支），所以发 `0x3073` 时别指望只有 EventManager 一个消费者。

剩下的“真实数值”缺口是**逐单位排名**：见 §5.1 的结论（客户端不跑模拟）。

工具：`tools/frida_nanm_hooks.py`（init/onEnter/onResetWnd/sc_nanm_open 时序）、
`tools/frida_nanm_redraw.py`（从 GL 线程改 state 后补调一次 onResetWnd，
用来验证 state→UI 的映射）。

### 5.3 “队伍”阵型崩溃（已修）

点主城左下“队伍”原来的崩溃链：

```
PM_LayerFormationMain::RefreshCurrentLayer+3904  (空 vtable)
  <- onResetWnd <- init <- TK_LayerGerCommand::enterGerEquip
```

**根因 1：`sc_ger_info` / `sc_ger_detail` 的应答多了一个字节。**
`TK_GerManager::onServerMsgRecv @0x1eafc40` 先 `SkipUINT16 + SkipUINT8` 再读
`u16 cmd`，payload 从 cmd 之后开始；`sc_ger_info @0x1eaf2c8` 依次读
`u16 a, u16 b, u16 count`。旧的 `WriteU8(0)` 让客户端把 count 读成 0，
GerManager 里一个 `GerData` 都没建；于是 `sc_ger_pos_list` 的
`getGerDataByUID` 全部 miss，`TK_TeamData+0x20[slot]->ger` 为 null，
`RefreshCurrentLayer` 拿它当对象解引用就崩了。
去掉这个 `u8` 后（`sc_ger_detail` 同样去掉），崩溃点后移。

**根因 2：神器等级为 0。**
修完 1 之后崩在：

```
PM_LayerFormationGerEquip::onResetWnd+2576  (0x152aaa8)
  w21 = [ger+0x184]        ; 神器等级
  objectAtIndex(w21 - 1)   ; 0 - 1 = 0xFFFFFFFF
```

`GerData::copyData @0x1eae0a8` 在字段 12 和 13 之间还读两个变长列表
（awake map、damage-rate map，各一个 u16 count）。两个 count 保持 0 时，
神器等级就是记录偏移 66 的那个 u8（快照偏移 74 = 第 13 个 u128 的首字节）。
把它写成 1（`WriteU32(0x01000000)`）即可。

结果：队伍界面完整显示（卡片、名字/等级/攻击/生命/速度、装备页签）。

**本轮补的队伍细节**：

- `fightPower`（u128，`GerData+0x158`）以前两半都写 0，队伍界面显示 `战力 0`。
  `SerBuffer::ReadUINT128 @0x1128fa0` 把 16 字节拆成两个 64 位 limb，
  `uint128_t` 高位在前，所以值要写在**后 8 字节**；现在按
  `attack*2 + hp` 写，界面显示 `2.11千`。
- `cs_ger_lieu_pos_list`（0x28D2）从 1B stub 改成 `u16 0 + u8 0`：
  `sc_ger_lieu_pos_list_readList @0x1e7ec28` 先读 u16 count，旧 stub 让客户端
  拿栈垃圾当 count 循环；MVP 没有副将，回空列表即可。
- `cs_ger_lieu_info_list`（0x28DB）改成 `u16 0`（空副将属性表）。
  字段格式备查：pos_list 每条 `u64 gerUID, u8 slot(-1), u16 equipCount,
  equipCount×u64 itemUID, u16 extraCount, extraCount×(u8,u16)`；info_list 每条
  `u8 index(-1), u16 specialID, u8 lock1, u16 atkID, u8 lock2, u16 hp, u8 lock3`。

**布阵（`PM_LayerFormationTeam`）也已修**

原来点布阵崩在两处：

```
PM_NodeFormationTeamEffect::onResetWnd+128  (0x15457f0)
  NSGameHelper::createSpriteFrame(NULL)     ; strnlen(NULL)
```

`PM_FormationEquipManager+0x21`（阵型 id）来自 `sc_formationequip_effect`
（0x46BC）应答的第 1 个字节；生成 stub 全 0，于是
`getFormationEffectTableIDEii(0, effectId)` 在表 61 里找不到行，
`PM_TableGetString(61, 0, "iconpath")` 返回 NULL。

把 0x46BC 改成自定义应答后，崩溃后移到 +1028：`PM_LayerFormationTeam::init`
固定建 5 个特效节点（effectId 1..5），每个节点调
`getActiveState(id)` / `getEffectParam(id)`；这两个函数在 map 里查不到时
会退回 `[manager+0x60]`（map 的 end 节点），把它的 `+0x29` 和首 8 字节
当数据读，越界后就崩。

最终应答（34B）：

```
u8  1      ; 阵型 id（回显请求里的值，0 则取 1）
u16 5      ; 5 个特效
5 × { u8 effectId(1..5), u8 active=0, u16 0, u16 0 }
u8  0      ; 列表后的尾字节
```

active=0 时客户端走“未解锁”分支，只碰表里的文案/图标，不再解引用参数
vector。布阵界面现在完整显示：队形、战斗力 2.11千、8 个队伍槽位、
超天火阵的 4 个特效（0/4、0/2、0/1、0/1）和终极效果说明。

表 61 = `xml/formation/formation_effect`（列：ID/formationid/effectid/
desc0/desc1/stype1/stypeneed1/stype2/stypeneed2/iconpath），
formation 1..4 各有 effect 1..5，effect 5 的 iconpath 为空（客户端容忍空串）。

**阵型效果的解锁与参数**

`FormationEquip_Effect` 的应答记录（`sc_formationequip_effect @0x12a4a60`）：

```
u8  effectId（map key）
u8  active（0/1，存到 +0x29，getActiveState 直接返回它）
u16 valueCount
valueCount × u64            ; 参数值，写进 param vector 的前 8 字节
u16 typeCount
typeCount × u8              ; 参数类型，写进 param vector 元素 +8
```

active=0 时客户端走“未解锁”分支：显示表里的 `desc0` 和 `暂未开启`；
active=1 时把 `desc1` 里的占位符用参数值填好（`%lld` 之类），
所以现在 effect 1 发 `{value=10, type=1}` 后界面显示
`全体精灵破甲+10`，其余 4 个仍是 `解锁后全体精灵获得…`。

**阵型宝石/星级（已打通）**

界面上的 `0/4`、`0/2`… 和 `有效星级：0` 不是来自这个包，而是
`PM_NodeFormationTeamEffect::onResetWnd+0x1e4` 那段：客户端把玩家的阵型宝石
按星级排序（`__introsort_loop`），取前 `stypeneed1` 个求和当“有效星级”。
宝石数组的来源：

```
for (team slot 0..7)
  team = TK_TeamData+0x20+slot*8
  PM_DataHelper::getItemDataByPos(team, 33, &item)   ; 位置 33 = 阵型宝石槽
  if (!item) continue
  template = ItemManager::getItemTempleteByID(item->itemID)
  if (template->+0x1b != stype1) continue             ; 宝石类型
  push(star)                                          ; 星级进数组
sort desc; sum top stypeneed1
```

相关表（客户端 `PM_FormationEquipManager` 构造时加载）：

- 表 59 `xml/formation/formation_slot`：`(stype 1..4, star 1..7)` → 槽位/属性池 id
  （1001、2001/2002、…、8001）
- 表 60 `xml/formation/formation_poor`：属性池 id → 9 组 `(attr, min, max)`
- 表 61 `xml/formation/formation_effect`：见上

**真机（本轮）**：阵型宝石从 `3105`（1级眩晕宝石 / Star 1）换成 `3503`
（7级眩晕宝石 / Star 5），队伍 → 布阵 的「全体精灵破甲+10」面板从
`有效星级：1` 变成 **`有效星级：5`**（`1/4` 的宝石计数不变，因为只有 1 颗）。
想再大就得给角色多配几只精灵，让 4 个槽位各带一颗 stype-1 宝石
（`formation_effect.stypeneed1 = 4` 才是求和上限 4×7=28）。

宝石是 `ItemData`，装备位置存在 `ItemData+0x48`（`setItemPos`），由
`ItemData::ReadFromEquipSteam @0x1ca8a28` 从**装备流**解析；`sc_item_bag`
走的是普通 `ReadFromItemSteam`，不带位置。装备到队伍结构则由
`sc_ger_pos_list` 的装备列表 → `TK_TeamData::equipUpByItemUID` →
`TeamDataStruct::equipUpItem(item, item->pos)`（pos 必须 1..65）。

**装备流字段顺序**（`ReadFromEquipSteam(buf, b=0)`，即 `sc_item_equip`
0x296D 用的路径，`attrCount=0` 时 49 字节）：

```
u64 itemUID            -> +0x20
u16 itemID             -> +0x28   （getItemTempleteByID 的 key）
u16 itemLevel          -> +0x2a
u8  rank               -> +0x2c
u64 gerID              -> +0x38
u8  pos                -> +0x48   （33 = 阵型宝石槽）
u32 f4c / u32 f5c
u8  f60 / f61 / f62
u16 upStar             -> +0x64
u16 attrCount
  attrCount × (u8, u8, u32)       （TK_ZItemAttribute::Read）
u16 f6a / u16 f6c / u64 f70
```

注意：装备流**没有**技能列表（`+0x80` 那个 CCArray 只有 `ReadFromItemSteam`
才填）。

`sc_item_equip`（`0x1ca9a44`）读 `u16 count` 后逐条 `ReadFromEquipSteam`：
按 uid 找已有物品并 `setItemGerID/setItemPos`，找不到就新建 ItemData 并
`sendTheDataToArray`（新建路径的 `itemNumber` 被显式置 0）。

**模板确认结果（`tools/frida_item_probe.py`，冷启动进主城后直接读）**

```
map=0x704730f1d8 templates=5943      # [[libgame.so+0x2c1ee48]]，count 在 map+0x28
tpl(3105) type=65 stype=1 star=1     # 存在；xml 里 5943 条全部入表
```

`ItemTemplete` 字段：`+0x18` u16 id、`+0x1a` Type(u8)、`+0x1b` SType(u8)、
`+0x20` Star(u8)。`initItemTemplete @0x1ca0834` 对每个 `<Item>` 节点无条件
`_M_insert_unique`，没有任何 Type 过滤，所以上一轮“模板缺失”的判断是错的。

**真正的原因：两条 bag 记录的字节数不对**

1. `ItemData::ReadFromItemSteam(buf, b=1)`（`0x1c91aa8`）只吃 **15 字段 /
   38 字节**，旧的 `WriteItemRecord` 写了 18 字段 / 48 字节。它读失败时
   **既不前进也不清零**，所以：
   - 只有 1 件物品时，多余的 10 字节没人读，读失败后 itemID 还留着上一次的
     合法值 → 看起来正常；
   - 有 2 件物品时，第 2 条的 uid 落进第 1 条的尾巴，`getItemTempleteByID`
     拿到垃圾 id → 崩在 `sendTheDataToArray+140`。
2. `cs_item_bag` 的**应答本身**是 `0x296A = sc_item_bag`（`0x1cb0094`），
   不是 `sc_item_new`：它先读 `u16 a, u16 b`（`a < b` 直接返回，`b == 1`
   整包重置），再交给 `sc_item_new` 读 `u16 count`。旧 payload 前面多写了一个
   `u8 0`，于是 `b` 读成 `0x0100`（不重置）、`count` 读成 `件数 << 8`：
   1 件靠“读失败保留旧值”混过去，2 件时 count=512，越界读进垃圾 → 同一个崩溃点。

修法：`WriteItemRecord` 按 38 字节重写；bag payload 统一由 `WriteItemBag`
生成（`u16 count+1, u16 1, u16 count, 每件 u64 uid + 38 字节`），应答和
`0x2984` push 共用同一份字节。

**已验证的接线**

| 帧 | 内容 | 作用 |
|---|---|---|
| `sc_item_bag` 0x296A | `u16 count+1, u16 1, u16 count, items` | 建 ItemData |
| push 0x2984 | 同上 | 加载门的 item bag 索引 |
| push 0x296D | `u16 1` + `WriteEquipRecord(3105, 3105, gerID, pos=33)` | 唯一能写 `ItemData+0x48` 的帧 |
| `sc_ger_pos_list` 0x28AB | `u16 1, u64 gerUID, u8 pos=1, u16 1, u64 3105, …` | `equipUpByItemUID` → `equipUpItem(item, 33)` |

顺序要求：`sc_item_bag` 会 `removeAllObjects` 并清空 item map，所以 **0x296D
必须排在 bag 之后**（`OnItemBag` 依次 push 0x2984、0x296D）。登录实测顺序是
`cs_role_info → cs_item_bag → cs_ger_pos_list`，所以 ger_pos_list 一定能看到
已经带 pos 的宝石。

效果 1（超天火阵，`stype1=1 stypeneed1=4`）与 `3105`（SType=1, Star=1）匹配：
布阵界面显示 `有效星级: 1`、进度 `1/4`；其余 3 个特效仍是 0/2、0/1、0/1。
宝石在“背包 → 神器 → 技能宝石”里显示 ×1（Type 65 归“技能宝石”桶）。

> 想要更大的星级得用更高 Star 的宝石（`3205` Star=2、`3303` Star=3…），
> 但一个队伍槽的 pos 33 只能放一颗，8 个槽要 8 个 ger，MVP 只有 1 个。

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
| 结算尾部 3 个 u32 是伤害/回合 | 分别是 `TK_NodeNanMan+0x64`、金币、徽章 |
| `createHulao` 的伤害参数能由 u32 直接给 | 伤害是 `scene+0x5a0`，由客户端用 HP 差算出来 |
| 结算界面显示“剩余3回合/第1回合” | 那是战斗场景的静态/天气文本，结算层不显示回合 |
| `p_fighter+0xc` 是 level | 是 slot：<=0 怪物槽（索引 `abs(slot)-1`）、1..10 玩家、>10 敌方格位 |
| 两单位都用 slot=10 就能打 | 两边都进玩家容器，敌方为空，开战即结束 |
| `slot=0` 是“世界BOSS 槽” | 索引 -1 越界写、`slot=-10` 写坏 `scene+0x4198`，都会崩 |
| 队伍崩溃是 `cs_ger_lieu_pos_list` stub 导致 | 先是 `sc_ger_info` 多一个字节导致 GerManager 为空，再是神器等级 0 |
| state=2 崩是因为排名/buff 字段缺失 | 是 `bossId` 不是 ger 类型，`getGerTempleteByID` 返回 null |
| `sc_nanm_open` 到达后面板会自己重绘 | 不重绘；`onResetWnd` 只在面板创建时跑一次 |
| state=3 就一定是战中 UI | 直接以 state=3 创建面板会缺 Boss 卡节点，只显示等待转圈 |
| 全局替换 libc `send` 做离线注入 | 会崩 gdbus；用 `PKQ_LOADING_SILENT` |
| `+0x188` 只写一次 | 实际在 `onServerMsgRecv` 逐条 +1；见 HANDOFF_M5 |
| bag 里加宝石崩是因为模板表缺 3105 | 模板表 5943 条全在，`tpl(3105)` 非空；是 bag 记录长度和应答前缀两个 bug |
| `WriteItemRecord` 写 18 字段 | `ReadFromItemSteam(b=1)` 只读 15 字段 / 38 字节，多出来的 10 字节会错位下一条 |
| `cs_item_bag` 的应答是 `sc_item_new` | `0x296A` = `sc_item_bag`（先读 `u16 a, u16 b`），前面不能有任何 `u8` |
| `sc_item_bag` 前可以有别的前缀字节 | `b != 1` 就不重置整包，`count` 会被读成 `件数 << 8` |
| 装备流和 item 流字段一样 | 装备流多 uid/gerID/pos，且没有技能列表 |
| 服务端回 state=3 就能出挑战按钮 | `onResetWnd` 在 state=3 下一次都不跑（原始 CCB + 转圈），必须靠客户端分支重定向 |
| `sc_nanm_open` 到达后客户端会重绘面板 | 只写字段；`TK_EventManager::sc_nanm_open` 尾部就是 `ret`，没有任何回调 |
| 倒计时归零会刷新面板 | 只 `showMessage` + 重发 `cs_nanm_open` + `unschedule` |
| 关/开世界BOSS 面板会重跑 `onResetWnd` | 节点被缓存，不重跑；只有新建节点时跑一次 |
| 挑战按钮靠 `TK_RoleData+0xbc` 控制 | `+0xbc > 2` 只控制 `+0x238` 自动挑战；`+0x208` 挑战面板由 state 3 分支直接 show |
| 动作流能扣敌方 HP | 客户端的改血 action logic 全是空 stub，动作只做演出 |
| `PM_ActionLogicRealHarm` 会扣血 | 只弹随机位置的伤害飘字 |
| `sc_nanm_rank_sync` 会下发排名 | 一个字节都不读 buffer，只重排文本 |
| `p_fighter+0x48` 能改结算百分比 | `showHarm` 开头会用 `+0x4c` 覆盖它，而 `+0x4c` 不是线字段 |
| 动作表 `xml/action` 带伤害数值 | 只有 actionName/effect 演出配置 |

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
TK_SceneGame::delayOver               0x1e46e28  ← createHulao 调用点 0x1e47470
TK_SceneGame::onAllover               0x1e46de0
TK_SceneGame::onMainOver              0x1e453b0  ← 0x1e458d8 扣伤害
TK_SceneGame::loadArmy                0x1e432c4  ← 0x1e43a04 累加伤害
TK_SceneGame::setReward               0x1e43e5c  ← 写 scene+0x4198/0x419c
TK_SceneGame::tickAniamtion           0x1e45be8
TK_SceneGame::LoadOneFight            0x1e44fec
TK_SceneGame::displayWeatherRound     0x1e42548  ← "剩余%d回合"
TK_SceneGame::changeTurnNum           0x1e44180  ← "第%d回合"

# 世界BOSS
TK_EventManager::sc_nanm_open         0x1c693d0  ← 只写 state/字段，尾部 ret，无回调
TK_NodeNanMan::onResetWnd 虚表槽      +0x428     ← init 槽 +0x40，onEnter 槽 +0x250
TK_NodeNanMan::onResetWnd state 分支  0x1de8380 (3) / 0x1de8b8c (4) / 0x1de8b44 (1) / 0x1de8e20 (2)
TK_LayerWindow::onEnter               0x1d7ada0  ← 基类 onEnter，之后才跑 onResetWnd
TK_NodeNanMan::cs_nanm_fight          0x1de7158
TK_NodeNanMan::onResetWnd             0x1de7fa0  ← +3864 = 0x1de8eb8 空 ger 模板崩溃
TK_NodeNanMan::tickCountToStart       0x1de7cd8  ← 倒计时与重请求
TK_NodeNanMan::onBattleClick          0x1de7348  ← 只调 cs_nanm_fight
TK_NodeNanMan::onAutoBattleClick      0x1de7218  ← 自动挑战开关
TK_GerManager::getGerTempleteByID     0x1ea67ec  ← bossId 查表，找不到就返回 null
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

# 队伍 / 阵型 / 物品
PM_LayerFormationMain::RefreshCurrentLayer  0x1536680
PM_LayerFormationGerEquip::onResetWnd       0x152a098  ← +2576 神器等级越界
PM_LayerFormationTeam::init                 0x1544e1c  ← 建 5 个特效节点
PM_NodeFormationTeamEffect::onResetWnd      0x1545770
PM_FormationEquipManager::getFormationEffectTableIDEii 0x12a451c
PM_FormationEquipManager::getActiveState    0x12a47e8
PM_FormationEquipManager::getEffectParam    0x12a4774
PM_FormationEquipManager::sc_formationequip_effect 0x12a4a60
PM_DataHelper::getItemDataByPos             0x12550c8
TeamDataStruct::equipUpItem                 0x1e7ffb4
TK_TeamData::equipUpByItemUID               0x1e802c4
TK_TeamData::sc_ger_pos_list_readList       0x1e806d8
TK_TeamData::sc_ger_lieu_pos_list_readList  0x1e7ec28
TK_TeamData::sc_ger_lieu_info_list          0x1e7a158

# 物品 / 装备
ItemManager::getItemTempleteByID      0x1c9b734  ← 模板 map 查询（未过滤 Type）
ItemManager::m_mapItemTemplete        0x2c1ee48  ← 全局槽，`[[base+slot]]` = map，count 在 map+0x28
ItemManager::initItemTemplete         0x1ca0834  ← 解析 xml/item 并无条件插入 5943 条
ItemManager::sendTheDataToArray       0x1ca70f8  ← +140 模板 null 时崩
ItemManager::sc_item_bag              0x1cb0094  ← 0x296A，读 u16 a, u16 b（b==1 整包重置）
ItemManager::sc_item_new              0x1caa6f8  ← 读 u16 count，然后 uid + ReadFromItemSteam(b=1)
ItemManager::sc_item_equip            0x1ca9a44  ← 0x296D，读 u16 count + ReadFromEquipSteam(b=0)
ItemData::ReadFromItemSteam           0x1c91aa8  ← 15 字段 / 38 字节（b=1 时）
ItemData::ReadFromEquipSteam          0x1ca8a28  ← 同上加 uid/gerID/pos，无技能列表
ItemData::setItemPos                  0x1ca2bf4  ← +0x48
ItemData::setItemUID                  0x1b68a34  ← +0x20
ItemData::setItemLevel                0x11ac8a8  ← +0x2a
ItemData::setItemRank                 0x1636738  ← +0x2c
ItemData::setItemUpStar               0x1c90e8c  ← +0x64
TK_ZItemAttribute::Read               0x1c91684  ← u8,u8,u32
```

---

## 8. 工具

| 脚本 | 用途 |
|---|---|
| `tools/m5_launch.sh` | 一键进主城（默认 fix27，自动唤醒屏幕） |
| `tools/patch_client_loading.py --m6 --m6b` | fix12 → fix27（allowShow、headFrame、CAS、showHarm2、世界BOSS 分支重定向） |
| `tools/frida_result_probe.py` | hook 结算函数 + setString + 自动打世界BOSS |
| `tools/frida_damage_probe.py` | 打印 `loadArmy` 的 p_fighter 列表、`+0x5a0` 与 `createHulao` 参数 |
| `tools/frida_nanm_state.py` | 读世界BOSS 面板 state/boss/HP/倒计时和各 CCBI 成员的 visible |
| `tools/frida_nanm_hooks.py` | 打 init/onEnter/onResetWnd/onServerMsgRecv/sc_nanm_open 的时序与当时 state |
| `tools/frida_nanm_redraw.py` | 在 GL 线程上改 state 再补调一次 onResetWnd（验证 state→UI 映射） |
| `tools/frida_label_chain.py` | 按文案（如 `挑战`）打印 CCLabelTTF 的祖先链及 visible |
| `tools/frida_item_template.py` | 登录期间打印 `getItemTempleteByID` 的 id 与返回（抢 100s 窗口） |
| `tools/frida_item_probe.py` | 直接读模板 map：条数 + 任意 id 的 Type/SType/Star（进主城后随时可跑） |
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

`vertical_slice.py` 现在也校验阵型宝石这条链：`cs_ger_pos_list` 的装备槽、
bag 里 38 字节记录、以及 `0x296D` 装备 push 的 `pos=33`。

当前最近提交：

```
1aeb562 feat(m6): equip the formation gem so the layout stars are real
3abb627 docs(m6): hand off the formation gem blocker and the item probe
51c2673 docs(m6): map the formation gem data path
b853e68 docs(m6): record the formation effect record layout and the gem gap
dcaca5b feat(m6): unlock the first formation effect with a real parameter
```

---

## 10. 一句话开工

> 动作流不用再试了（5.1 已确认客户端不改 HP）。要在结算里看到逐单位伤害
> 排名，只有两条路：给客户端打补丁让它显示服务端下发的数字，或改用
> `sc_nanm_last_info_win @0x1de70d0` 的“战报”面板。
>
> 上一版列的两个拦路石**都已清掉**（详见 5.2）：
> 1. `state+0x50` 的正主是 `0x3084`，带一个 `u64` 就够了，`0x3073` 不必发；
> 2. 结算页「确定」**本来就回得到世界BOSS 面板**。上次卡在
>    `TK_SceneReconnect` 是在**战斗应答之后立刻 push** 把 socket 弄坏导致的；
>    把 push 挪到 `cs_nanm_open` 应答之后就没有了，可以连打。
>
> 所以现在直接做这两件：
> 1. state 4 领奖流程；
> 2. `sc_nanm_last_info_win`(0x307d) 的战报面板。
>
> 阵型星级想更大：给 role 多几个 ger + 更高 Star 的宝石即可，链路已经通了
> （`EnsureStarterInventory` 里加 id，`OnItemEquip`/`OnGerPosList` 按槽发）。
