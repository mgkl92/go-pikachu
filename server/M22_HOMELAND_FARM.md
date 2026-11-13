# M22 家园种植（PM_HomeLandInterface 0x4eed 家族，`xml/homeland`）

> 状态：**批 4 的第二个自建模块，切片 1 + 2 都已落地**（schema 仍是 **v30**，
> 这一轮没有动表）。
> 切片 1（种植循环）：`cs_homestead_get_info` 0x4eed / `cs_homestead_seeding` 0x4ef7 /
> `cs_homestead_harvest` 0x4ef5 / `cs_homestead_uproot_seed` 0x4ef3；
> 切片 2（加成与日志）：`cs_homestead_addenergy` 0x4eff → 0x4f00、
> `cs_homestead_get_log` 0x4f02 → 0x4f03。
> 协议级断言：`tools/vertical_slice.py` 28c–28e + 28e'/28f'（13 条，212 条 ×2）、
> `tools/persistence_check.py` phase 38 + 41（7 条，166 条）。
> 客户端入口是自建面板 `tools/frida_module_host.py --module farm`
> （`tools/modules/farm.json`，6 个按钮），屏幕规格见 `CLIENT_HARNESS.md` §11。
> **真机渲染已验（2026-11-13）**：主城的入口是 **805 种植园建筑**（不是 401 图标），
> 把 `homeland_build` 的 server type 2 升到 1 后图标亮起；点进去后六条回包
> 全部被 `tools/frida_module_host.py --module farm --expect` 截到（§4.2 / §5.3）。
> 上一轮归因的 `xml/functions vip="1"` **不成立**：客户端根本不解析 functions 的
> `vip` 属性，灰掉的原因是建筑等级 0。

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

### 4.2 进入家园场景（2026-11-13 已打通）

0x4eee **只有活着的家园场景才会解析**（§2.1 的 vtable 注册）。上一轮把主城图标
灰掉的原因归到 `xml/functions` 的 `type=401 vip="1"` 上，本轮证明**和 VIP 无关**：

- 主城里的家园入口不是 401 的图标，而是 **805 种植园**建筑：
  `PM_LayerHome::initFunctions` 调 `PM_NodeFunctionShow::create(0x325, 1)`
  （0x325 = 805），`xml/functions` 里它同样是 `level=25 vip=1`；
- `vip` 属性客户端根本不读：`PM_FunctionItem::init @0x13b0de4` 只解析
  `type` / `level`；唯一读 `vip` 的是 `PM_ActivatyRestrict::init @0x13b08a4`
  （只服务于聊天/副本的 restrict 表）；
- 真实原因是**家园建筑等级为 0**：`homeland_build` 里 server type 2（种植园）是 0，
  客户端标签打「等级:0 种植园」并画锁；`PM_NodeFunctionShow::showLockEffect
  @0x1b23d64` 只比较角色等级（50）和功能等级（25），401 的等级门槛早就过了。

修法（**没有新增家园玩法**）：

1. 用现成的 `cs_home_build` 0x5143 把 server type 2 升到 1：
   `--fire 5143:5144:00000002`（5000 金币）；重进主城后标签变
   「等级:1 种植园」、建筑亮起；
2. 点进去后客户端崩在 **`cs_homeboss_info` 0x3d55**：generated stub 回的 0x3d56
   让 `PM_NodeHomeBossBoss::init` 拿到 null card，`PM_HomeBossImage::getCard()+0`
   读 `0x20` 段错误（tombstone 在 GLThread）。`World::ShouldAnswer` 现在把
   0x3d55 静默（和 `cs_activity_get_list` 同一类），场景不再建那颗 boss；
3. `tools/modules/farm.json` 的 handler 原来写的是 Ghidra 地址，而宿主是
   `base + handler`（运行时偏移 = Ghidra vaddr - 0x100000），六条 hook 全部
   偏了 1 MiB，`--expect` 永远不命中。现在改成
   0x12f02fc / 0x15f7838 / 0x15f789c / 0x15f7984 / 0x12f07b4 / 0x12f0a20。

边界：`homeland_build` 的初始等级仍是 M21 的模型（新角色全 0，靠 `cs_home_build`
升级），所以**新库第一次进主城仍然是灰的**；要复现真机这一步，先把 type 2 升到 1。
`cs_monthVip_info` 0x396d 仍是 stub，但它是月卡面板数据（`PM_MonthCardData` 的
15 个标量 + 2 个 `p_reward_info2` + 2 个 u8），**和角色 VIP 等级
（`sc_role_info` 第 13 字段 `setVipLevel` / 0x2783）不是同一条链路**，补齐它也不会
点亮这个图标。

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

基线：`vertical_slice` **212 ×2**（原 206 + 7，旧记的 213 是计数偏差）。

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

### 5.3 真机（2026-11-13 已进场景）

进入主城后先把 805 种植园升到 1（`homeland_build` 里 type 2 = 0 → 1，5000 金币），
再点主城的「种植园」；`cs_homeboss_info 0x3d55` 已静默，场景不再崩。

服务端日志（同一次会话，`[db] schema at version 32 (was 32)`、`M5 PASS`）：

```
[world] homestead info role=1 energy=0/3 machines=6 1:- 2:- 3:- 4:- 5:- 6-
[net] session 1 cmd=0x4eed in=0B -> out=185B
[world] homestead seeding role=1 machine=1 seed=30005 end=1794537974 harvest=10137
[net] session 1 cmd=0x4ef7 in=3B -> out=24B
[world] homestead addenergy role=1 machine=1 applied=0 bonus=0% cooldown=0 energy=0/3
[net] session 1 cmd=0x4eff in=5B -> out=14B
[world] homestead log role=1 rows=5
[net] session 1 cmd=0x4f02 in=0B -> out=107B
[world] homestead harvest refused role=1 machine=1 planted=1 left=114
[net] session 1 cmd=0x4ef5 in=1B -> out=24B
[world] homestead uproot role=1 machine=1 planted=1
[net] session 1 cmd=0x4ef3 in=1B -> out=24B
```

宿主在**活着的家园场景**里一次跑完六个按钮，六条回包全部命中：

```
$ ~/pkq-venv/bin/python -u tools/frida_module_host.py --module farm \
    --press info,seed,energy,log,harvest,uproot \
    --expect homestead_info,homestead_seeding,homestead_addenergy,homestead_log,homestead_harvest,homestead_uproot
   | <homestead_seeding 24B 01 75 35 6a f6 79 f6 00 00 27 99 ... seed=30005 end=1794537974 ...>
   | <homestead_harvest 24B 01 75 35 6a f6 79 f6 00 00 27 99 ... productTimes=1 start=1794537854>
   | <homestead_log 107B 00 05 ... rows=5 role=vsh11106 type=1 ... type=2 target=30005 ...>
   | <homestead_uproot 24B 01 00 00 ... number=1 seed=0 end=0 harvest=0 ...>
   | <homestead_info 185B ... role=vsh11106 energyTimes=0 ... count=6 ...>
   | <homestead_addenergy 14B ... roleID=1 number=1 energyTimes=0 addEnergy=0 ...>
   expect   ... -> PASS
```

`info` / `addenergy` 两条在 `state['visible']` 之外，`--expect` 从完整 log 里匹配；
六条名字都在，PASS。收获这次是**未熟拒绝**（离成熟还有 114 秒），拔苗后地变空，
所以 `harvest` 回的是那一行、`uproot` 回全 0——这正好对上 §2.2 的「一条机器行」布局。

> 计数说明：HEAD 实测 `vertical_slice` 是 **212 PASS**（`farma`/`farmb` 同库换账号），
> 文档旧记的 213 是原有计数偏差；本次改动没有增删断言。`persistence_check` 仍是 166。

---

## 6. 复现

```bash
# 协议 + 持久化
rm -f /tmp/vs.db*; ./build/pkq-server --port 12410 --db /tmp/vs.db &
python3 tools/vertical_slice.py 12410 farma     # 212 PASS
python3 tools/vertical_slice.py 12410 farmb     # 212 PASS（同库换账号）
python3 tools/persistence_check.py --port 12411 --db /tmp/pc.db --account pcfarm  # 166 PASS

# 真机（客户端在跑）。先把 805 种植园的等级升到 1（只需一次；新库默认 0）：
#   ~/pkq-venv/bin/python -u tools/frida_module_host.py --module home --fire 5143:5144:00000002
# 然后点主城的「种植园」进场景，再跑六条按钮 + --expect：
export PATH="$HOME/android-sdk/platform-tools:$PATH"
~/pkq-venv/bin/python -u tools/frida_module_host.py --module farm \
  --press info,seed,energy,log,harvest,uproot \
  --expect homestead_info,homestead_seeding,homestead_addenergy,homestead_log,homestead_harvest,homestead_uproot
~/pkq-venv/bin/python -u tools/frida_module_host.py --remove
grep -E "homestead" /tmp/pkq_srv.log | tail -12
sqlite3 data/pkq.db "select * from homeland_machine;"
```

种子的来源：`xml/homeland` 的 5 个 `typeid` 是普通背包道具，测试里用
`mail_grant(..., 30005, 3)` 发，真机上可以直接写 `item` 表。
