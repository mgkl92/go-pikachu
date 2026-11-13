# M22 家园种植（PM_HomeLandInterface 0x4eed 家族，`xml/homeland`）

> 状态：**批 4 的第二个自建模块，切片 1 + 2 都已落地**（schema 仍是 **v30**，
> 这一轮没有动表）。
> 切片 1（种植循环）：`cs_homestead_get_info` 0x4eed / `cs_homestead_seeding` 0x4ef7 /
> `cs_homestead_harvest` 0x4ef5 / `cs_homestead_uproot_seed` 0x4ef3；
> 切片 2（加成与日志）：`cs_homestead_addenergy` 0x4eff → 0x4f00、
> `cs_homestead_get_log` 0x4f02 → 0x4f03。
> 协议级断言：`tools/vertical_slice.py` 28c–28e + 28e'/28f'（13 条，213 条 ×2）、
> `tools/persistence_check.py` phase 38 + 41（7 条，166 条）。
> 客户端入口是自建面板 `tools/frida_module_host.py --module farm`
> （`tools/modules/farm.json`，6 个按钮），屏幕规格见 `CLIENT_HARNESS.md` §11。
> **真机渲染未验，而且这一轮确认了原因**（§4.2）：六条回包全部只在活着的家园场景里
> 派发，主城按下按钮后服务端照做、客户端不解析——连 `PM_HomeLandInterface::
> onServerMsgRecv @0x13f1978` 都不触发。

---

## 1. 目标与边界

**目标**：家园六个地块能「种下去 → 到点成熟 → 收获拿钱 → 拔苗」。这是批 4 里
最接近「一屏能玩」的循环。

**做**：

- `cs_homestead_get_info` 0x4eed：角色信息 + 六个地块；
- `cs_homestead_seeding` 0x4ef7：扣种子、写开始/结束时间、算产量；
- `cs_homestead_harvest` 0x4ef5：熟了才给钱（金币 + 徽章），给完清空地块；
- `cs_homestead_uproot_seed` 0x4ef3：拔苗（不退种子）。

**切片 2 做**：

- `cs_homestead_addenergy` 0x4eff：给自己某块正在长的地「加能量」——每次 +10% **收获加成**
  （不是加速计时器，见 §2.5），并记冷却与每日次数；
- `cs_homestead_get_log` 0x4f02：家园日志（种/拔/加能量/收获），按角色一个内存环；
- 收获时把 `add_energy` 百分比并入产量（`harvest * (100 + add_energy) / 100`），
  这样机器面板上显示的「+N%」和真正拿到的钱是同一个数。

**不做**：

- 机器解锁 `cs_homestead_unlock_machine` 0x4ef1（钻石买地）——**故意不做**，见 §4.1；
- 守护精灵 / 交配（0x4ef9、0x4efb 一串）：信息块里全填 0；
- 朋友家园（0x4eef/0x4f04）、基因融合、合成（0x4f05/0x4f09/0x4f0b）。

---

## 2. 反编译结论

### 2.1 `cs_homestead_get_info` 0x4eed → `sc_homestead_get_info` 0x4eee

```bash
python3 tools/proto_extract.py --code ../reverse/code --cmd 0x4eed
# 20205 -> expects 20206 (+1)，空体
# callers: PM_HomeLandInterface::onLoadingScene / onServerMsgRecv,
#          PM_LayerHomeLandMain::tickGetInfo, PM_LayerTrainerSkillMain::goHomeStead
```

提取工具对 0x4eee 报 `{"missing": "0x4eee"}`，**这是对的**：它不在
`PM_HomeLandInterface::onServerMsgRecv @0x13f1978` 的 switch 里（那个 switch 只有
mating / unlock / log / uproot / mating_to_friend）。构造 `PM_HomeLandInterface
@0x13f0068` 时是这么注册的：

```
SocketClient::registerResponseObject(0x4eee, this + 0x80)
```

即「把 0x4eee 交给本对象 vtable +0x80 的那个槽」，那就是
`PM_HomeLandInterface::sc_homestead_get_info @0x13f02fc`（248 字节）。它第一件事是
`(*(vtable+0x40))(this+0x38)`（= `PM_HomeSteadData::read`），然后比较精灵 UID，
再取服务器时间刷新倒计时。

`PM_HomeSteadData::read` 的读序：

```
PM_HomeSteadInformation::read  @0x13f8f48
  string roleName  +0x18
  u8   +0x20    u8  +0x21    u32 +0x24    u8  +0x28   u16 +0x2a
  u64  +0x30 (精灵 UID，0 = 没放守护精灵)
  u16  +0x38    u16 +0x3a    u32 +0x3c    u32 +0x40
u16 n ; n × PM_HomeSteadMachine::read
```

`PM_HomeSteadMachine::read @0x13f8b90` 只读 `u8 number`，真正的字段在
`PM_HomeSteadMachine::update @0x13f8bd8`（vtable +0x48）：

```
u16 seedItemID   u32 endSecond   u32 harvest   u32 addEnergy
u32 addEnergyStop  u8 productTimes  u32 startSecond
```

→ **一机器 24 字节**（1 + 2 + 4 + 4 + 4 + 4 + 1 + 4），八个地块 185 字节
（信息块 37 = 2+n 名字 + 1+1+4+1+2+8+2+2+4+4，加 2 字节数量）。

> 想确认「`u8 number` 后面紧跟的是什么」时的正路：vtable 里的指针在文件里全是 0，
> 要用 `.rela.dyn` 的重定位表把 addend 捞出来（`r_addend + 0x100000` = Ghidra 地址），
> 槽 +0x48 就是 `update`。别靠猜。

### 2.2 三个动作的回复都是「一行机器」

`PM_LayerHomeLandMain::updateMachineWithSerBuffer @0x16f7314` **只读一台机器**
（没有 count，也没有循环），所以：

| 请求 | 回复 | 体 |
| --- | --- | --- |
| `cs_homestead_seeding` 0x4ef7 `u8 machine, u16 seedItem` | 0x4ef8 | 24B 机器行 |
| `cs_homestead_harvest` 0x4ef5 `u8 machine` | 0x4ef6 | 24B 机器行 + 一段奖励 |
| `cs_homestead_uproot_seed` 0x4ef3 `u8 machine` | 0x4ef4 | 24B 机器行 |

`sc_homestead_seeding @0x16f6xxx` 先检查场景开没开（`PM_HomeSteadData::isOpen`），
然后 `updateMachineWithSerBuffer` + `updateHomeLandBaseInfo`；
`sc_homestead_harvest` 在机器行之后还调一次
`PM_RewardView::readRewardTemplateValue @0x1cc9a58`（**本服务端不发这一段**，
见 §4.3）。

### 2.3 `xml/homeland`

```
<HomeLand level="25">
  <Machines>   Machine Number=1..6 needLevel=25/40/55/70/85/100 needDiamond=0/200/400/800/1200/2000
  <Seeds>      Seed typeid=30005/30010/30013/30014/30015  type=1..5  ripeTime=0  price=0
  <Products>   Product level=N basecoin=10137 basereputation=60   (从 25 级起)
  <MonsterAddPersent>  (守护精灵加成，未做)
```

- `ripeTime` 全表是 0（真实成长期在种子道具上，`xml/item` 里没有直接字段），
  所以成熟时长是**服务端自己的取值** `kHomeSeedRipeSeconds = 120s`；
- 产量按角色等级取 `Products` 里 ≤ 该等级的最高行（低于 25 级取第一行），
  金币 = `basecoin`，徽章 = `basereputation`；
- 地块归属看 `needLevel`，但客户端 `PM_LayerHomeLandMain::tryActivateMachine`
  **只按「服务端发了几台」画**，没有自己的等级判断，所以本服务端六块全开
  （解锁命令 0x4ef1 没做，见 §4.1）。

---

### 2.4 切片 2 的两条命令（加能量 / 日志）

| 命令 | 请求 | 解析方 | 回包 |
|---|---|---|---|
| `cs_homestead_addenergy` 0x4eff | `u32 ownerRoleID, u8 machineNumber`（`PM_NodeHomeLandMachine::onAddEnergyClicked` 传地主 id，所以本来也能给好友的地加） | `sc_homestead_addenergy @0x13f07b4` | `u32 roleID`（**必须等于地主 id，否则整帧被忽略**，`if (getRoleID() != value) goto end`）、`u8 machineNumber`、`u8 energyTimes`（`setEnergyTimes` → 信息块 +0x20）、`u32 addEnergy`（`setAddEnergy` → +0x28）、`u32 addEnergyStop`（`setAddEnergyStopTime` → +0x2c） |
| `cs_homestead_get_log` 0x4f02 | 空 | `sc_homestead_get_log @0x13f0a20` → `pushLogWithSerbuffer` → `PM_HomeSteadLog::read @0x13f99c4` | `u16 n` + `n × (string roleName, u8 type, u8 mark, string target, u8 machineNumber, u32 triggerTime)`；客户端最多留 `0x13` 行，多的丢最旧的 |

#### `addEnergy` 是「收获加成百分比」，不是加速

这是本轮最容易看错的地方。第一眼会以为「加能量」是缩短生长时间，因为字段名和
`addEnergyStop` 一起出现；实际客户端是这么用它的：

- `PM_LayerMachineInformation::updateMonster @0x17afxxx` 把 `getAddEnergy()` 直接
  `sprintf("%d%%")` 印在机器面板上，并把它并进产量：
  `uVar15 = base + ((种子加成 + 家族科技 + addEnergy) * base) / 100`；
- `canAddEnergy @0x13f8a54` 的条件是「有种子、`endSecond != 0`、不在忙、
  **`addEnergyStop < now < endSecond`**」——所以 `addEnergyStop` 是**冷却结束时间**，
  不是加速截止时间；
- 没有任何地方用 `addEnergy` 去减 `endSecond`。

所以本服的实现是：一次加能量 `add_energy += 10`，`add_energy_stop = now + 30`，
每日 3 次（`energyTimes`），收获时 `harvest * (100 + add_energy) / 100`。

#### 顺带修正：信息块第一个 u8 是 `energyTimes`，不是等级

切片 1 把 `min(role->level, 255)` 写在信息块 +0x20，而
`getEnergyTimes`/`setEnergyTimes @0x13f9xxx` 动的正是**字节 +0x20**，
`PM_LayerHomeLandMain::updateHomeLandBaseInfo` 把 `energyTimes` 和 `matingTimes`
并排印在「金币/声望」上方。也就是说切片 1 在真机上把「剩余加能量次数」显示成了
角色等级（50 级 → 面板写 50）。信息块**整体没有等级字段**，现在 +0x20 写当日
剩余次数（3）。

## 3. 服务端模型

- `Role::HomelandMachine {seed_item, start_sec, end_sec, harvest, add_energy,
  add_energy_stop, product_times}`，`Role::homeland_machines` 是
  `unordered_map<uint8_t, HomelandMachine>`（key = 机器号 1..6）；
  `seed_item == 0` 即空地块；
- 表 `homeland_machine(role_id, number, seed_item, start_sec, end_sec, harvest,
  add_energy, add_energy_stop, product_times, PK(role_id, number))`，**空地块不落行**；
- `Repository::LoadHomelandMachines` / `SaveHomelandMachines` 挂在 `LoadRole` /
  `SaveRole` 里；`SaveRole` 每帧不跑，`homeland_machines_dirty` 只在种植/收获/拔苗后置位；
- 指令：`World::OnHomesteadInfo / OnHomesteadSeeding / OnHomesteadHarvest /
  OnHomesteadUproot / OnHomesteadAddEnergy / OnHomesteadGetLog`，
  `ResponseCommandFor` 加六条（都是 +1，和宝典不一样）。
- **加能量**（0x4eff）：`add_energy += kHomeEnergyPercent(10)`，
  `add_energy_stop = now + kHomeEnergyCooldown(30)`，当日次数记在
  `role_daily`（`kDailyHomeEnergy = 5`），上限 `kHomeEnergyPerDay = 3`；
  只有「有种子 + 正在长（`end_sec > now`）+ 冷却已过 + 还有次数 + 地主是自己」才生效，
  否则原样回当前值（客户端按同一组条件灰按钮，不会因此漂移）。
- **收获**（0x4ef5）：`coin = harvest * (100 + add_energy) / 100`，
  徽章仍是 `xml/homeland` 的 `basereputation`。
- **日志**（0x4f02）：每个角色一个 `std::deque`（`kHomeLogMaxRows = 19`，超出丢最旧的），
  **只在内存里**：日志是纯 UI 便利（`PM_HomeSteadLog` 把字段格式化成一句话），
  不值得像 `mail` 那样配一张表加清理作业。代价是重启清空（§4.5）。
  `type` 1 = 收获（客户端文案 20000245 会带上产量数字），2 = 其他（种/拔/加能量）；
  `mark` 恒 0。

**错误处理**：这三个动作**没有错误命令**（客户端没有 `sc_homestead_error` 的
switch 分支），所以拒绝时是把**当前那一行**原样回一遍——客户端 `updateMachineData`
按机器号就地合并，等于「状态没变」，不会出现客户端与服务器漂移。

---

## 4. 残余与已知取舍

### 4.1 地块解锁**故意**不做

`cs_homestead_unlock_machine` 0x4ef1（`u8 machine`，价格 = 表的 `needDiamond`）
不发：本服六块地全开（§2.3），而它的回复是一行 24 字节的机器行、**没有任何失败通道**
（`sc_homestead_unlock_machine @0x13f0a68` 只在读成功时 `CCArray::addObject`）。
也就是说「已经全部解锁」时无论回什么都会在客户端数组里多出一台机器（第 7 块地），
而不回又违反一问一答。真要做，得先把「下发几块地」改成从库里读解锁数量，
那是另一刀（会改 `get_info` 的形状，`vertical_slice` 的六块地断言也要跟着改）。

### 4.2 真机渲染未验（本轮）

0x4eee **只有活着的家园场景才会解析**（§2.1 的 vtable 注册）。本轮没能进入家园：

- 主城底部那对箭头（`PM_LayerHome::goBigWorld` / `PM_LayerBigWorld::onTurnleftClicked`）
  只在**主城 ↔ 大世界**之间切；
- 家园入口是 `xml/functions` 的 `type=401`（`level=25`、`vip="1"`、图标
  `name_lianjingongchang.png`），本轮在设备上没找到图标位置；
- 期间 QuickSDK 的「红包」webview（本地 stub 页 `local user center stub`）
  反复盖住主城，taps 被它吃掉。

已验证的部分：真机发出的 0x4eed 服务端确实回了 `out=185B`（六块空地），
0x4ef7/0x4ef5/0x4ef3 回 `out=24B`；客户端不崩、不报错。**渲染待进家园场景时补**。

**切片 2 把这条原因钉死了**：在真机上把 `PM_HomeLandInterface::onServerMsgRecv
@0x13f1978`（任何 0x4exx 回包的总派发）也 hook 上，按 `[ log ]` / `[ energy ]`
**一次都没有触发**；同时服务端日志照常打出 `homestead log role=1 rows=3`、
`homestead addenergy ... bonus=20%`。也就是说请求是发的（`onLoadingScene` 里
`cs_homestead_get_info` + `cs_homestead_get_log` 一起发），回包在主城**没有任何接收者**，
连宿主也截不到帧。这一屏的验收只能靠「服务端日志 + 库」。

### 4.3 收获的奖励弹窗

`sc_homestead_harvest` 的尾巴是 `PM_RewardView::readRewardTemplateValue`
（`u8 type` + `u32 packed`，type 2 = 道具、7 = 模板）。本服务端**不发**这段：
客户端的读法第一件事是 `ReadUINT8`，读不到就直接 `goto` 返回，所以弹窗不出现，
而金币/徽章已经在服务端结算并用 `PushCurrency` 推了。要弹窗得再补这段打包。

### 4.4 其他

- 信息块里的守护精灵 / 交配字段全 0：本服没有「放精灵到家园」这套玩法，
  客户端会按「没有守护精灵」画（`TK_GerManager::setGerInHomeLand(0, false)`）；
- `product_times` 固定 1（一次成熟一次收获）；
- 拔苗不退种子（和客户端「拔苗」语义一致）；
- 收获给的徽章字段是 `role->badge`，和客户端顶栏徽章同源；
- 加能量的**产量**只看服务端：客户端面板上那个 `+N%` 是 `add_energy` 自己，
  它和真正结算的比例是同一个数，但客户端不会预先算出「能拿多少」。

### 4.5 家园日志不落库

日志环在 `World::homeland_logs_`（内存），重启清空。`persistence_check` phase 41
把这一点写成了断言（重启后 `u16 n == 0`），同时也断言 `energyTimes` 是**落库的**
（`role_daily` 的 `kDailyHomeEnergy`），所以「次数」不会被重启白送。

---

## 5. 验收

### 5.1 协议级（`tools/vertical_slice.py` 28c–28e + 28e'/28f'，共 13 条）

```
[PASS] cs_homestead_get_info answers the role and its six empty plots
[PASS] cs_homestead_seeding plants a seed and consumes it
[PASS] cs_homestead_get_info reports the plot that was just seeded
[PASS] cs_homestead_seeding refuses a plot that is already growing
[PASS] cs_homestead_harvest refuses a plot that is not ripe yet
[PASS] cs_homestead_uproot_seed empties the plot and get_info follows
[PASS] cs_homestead_get_info reports energyTimes = 3 before any add-energy
[PASS] cs_homestead_addenergy raises the plot's harvest bonus and spends one add
[PASS] a second add-energy inside the cooldown changes nothing
[PASS] add-energy for someone else's homestead is a no-op
[PASS] the plot's bonus and cooldown are what get_info reports
[PASS] cs_homestead_get_log replays the plant/uproot/plant/energy trail
```

（28c 的第一条现在还断言 `energyTimes == 3`，这是 §2.4 那个「+0x20 不是等级」修正的
回归检查。）

基线：`vertical_slice` **213 ×2**（原 206 + 7）。

### 5.2 持久化（`tools/persistence_check.py` phase 38 + 41，共 7 条）

```
[PASS] cs_homestead_seeding writes the plot to homeland_machine
[PASS] a ripe plot from the db pays its harvest and empties itself
[PASS] the harvested plot stays empty and the coins stay paid after a restart
[PASS] cs_homestead_addenergy turns one energy into a harvest bonus
[PASS] the bonus and its cooldown are in homeland_machine
[PASS] a ripe plot pays its bonus-scaled harvest and empties itself
[PASS] the log lists the harvest, does not survive a restart, and energyTimes is
```

phase 41 的顺序值得一提：种下 → 加能量（+10%）→ **重启**（因为要把 `end_sec` 用 SQL
推到过去）→ 收获，所以日志里只剩「收获」那一行（环是内存的，§4.5），而
`energyTimes` 从库里读回来是 2（= 3 - 1）。

基线：`persistence_check` **166**（原 162 + 4），schema **v30**（这一轮没动表）。

### 5.3 真机（部分，原因见 §4.2）

切片 1：

```
[net] session 13 cmd=0x4eed in=0B -> out=185B
[world] homestead info role=1 level=50 machines=6 1:- 2:- 3:- 4:- 5:- 6-
```

切片 2（2026-11-13 09:2x，`[db] schema at version 32 (was 32)`、`M5 PASS`）：

```
[world] homestead info role=1 energy=3/3 machines=6 1:- 2:- 3:- 4:- 5:- 6-   <- 客户端自己发的
[world] homestead seeding role=1 machine=1 seed=30005 end=1794533184 harvest=10137
[world] homestead addenergy role=1 machine=1 applied=1 bonus=10% cooldown=1794533098 energy=2/3
[world] homestead addenergy role=1 machine=1 applied=1 bonus=20% cooldown=1794533167 energy=1/3
[world] homestead log role=1 rows=2   ->   之后 rows=3
```

库：`homeland_machine = (1, 1, 30005, 1794533064, 1794533184, 10137, **20**, 1794533167, 1)`
（第 7 列就是 `add_energy`，两次加能量各 +10）。

六条回包**一条都截不到**（宿主连 `PM_HomeLandInterface::onServerMsgRecv @0x13f1978`
也 hook 了，`[ log ]`/`[ energy ]` 按下后零触发），所以面板按钮在真机上是
「fire-and-forget」，验证只能看服务端日志 + 库；这是 §4.2 的同一条原因在切片 2 上的
再确认。面板本身（6 个按钮）用截图确认可点、不崩。

---

## 6. 复现

```bash
# 协议 + 持久化
rm -f /tmp/vs.db*; ./build/pkq-server --port 12410 --db /tmp/vs.db &
python3 tools/vertical_slice.py 12410 farma     # 213 PASS
python3 tools/vertical_slice.py 12410 farmb     # 213 PASS（同库换账号）
python3 tools/persistence_check.py --port 12411 --db /tmp/pc.db --account pcfarm  # 166 PASS

# 真机（客户端在跑）。六条回包在主城都截不到（§4.2），所以按钮不带 --expect，
# 结果看服务端日志和库：
export PATH="$HOME/android-sdk/platform-tools:$PATH"
for b in seed energy log harvest uproot info; do
  ~/pkq-venv/bin/python -u tools/frida_module_host.py --module farm --press $b
done
~/pkq-venv/bin/python -u tools/frida_module_host.py --remove
grep -E "homestead" /tmp/pkq_srv.log | tail -8
sqlite3 data/pkq.db "select * from homeland_machine;"
```

种子的来源：`xml/homeland` 的 5 个 `typeid` 是普通背包道具，测试里用
`mail_grant(..., 30005, 3)` 发，真机上可以直接写 `item` 表。
