# M22 家园种植（PM_HomeLandInterface 0x4eed 家族，`xml/homeland`）

> 状态：**批 4 模块 2，切片 1 + 2 + A10–A14 收尾均已落地**（schema **v37**）。
> A10–A14（收获奖励尾巴 / 地块解锁 / 朋友家园 / 家园合成 / 守护精灵与交配）的
> 命令、错误码、数据表与断言见 §7；下方 §1–§5 保留切片 1 + 2 的原始侦察记录。
> 切片 1（种植循环）：`cs_homestead_get_info` 0x4eed / `cs_homestead_seeding` 0x4ef7 /
> `cs_homestead_harvest` 0x4ef5 / `cs_homestead_uproot_seed` 0x4ef3；
> 切片 2（加成与日志）：`cs_homestead_addenergy` 0x4eff → 0x4f00、
> `cs_homestead_get_log` 0x4f02 → 0x4f03。
> 协议级断言：`tools/vertical_slice.py` 28c–28e + 28e'/28f'（13 条，286 条 ×2）、
> `tools/persistence_check.py` phase 38 + 41 + 41a/41b（192 条）。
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

- 机器解锁 `cs_homestead_unlock_machine` 0x4ef1（钻石买地）——切片 1/2 时未做，A11 已补齐（§7.2）；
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
  **只按「服务端发了几台」画**，没有自己的等级判断；切片 1/2 时六块全开，
  A10–A14 后改为按 `role.homeland_unlocked` 下发已解锁前缀（§7.2）。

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

### 4.1 地块解锁（A11 已补齐，见 §7.2）

切片 1/2 曾把 `cs_homestead_unlock_machine` 0x4ef1 记为「故意不做」：原因是它的
回复 `sc_homestead_unlock_machine @0x13f0a68` 是一行 24 字节机器行、只做
`CCArray::addObject` 没有失败通道，而当时 `get_info` 固定下发六块地，六块全解锁后
再回一行会让客户端多出第 7 块。A11 按原计划先把 `get_info` 改成**按 DB 的
`homeland_unlocked` 只下发已解锁前缀**，再接 `0x4ef1→0x4ef2`；顺序/等级/钻石/已解锁
拒绝改用 `0x4eec sc_homestead_error` 单 u8 toast（错误码见 §7.1），成功才扣钻并写库。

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
   读 `0x20` 段错误（tombstone 在 GLThread）。当时 `World::ShouldAnswer` 把
   0x3d55 静默（和 `cs_activity_get_list` 同一类），场景不再建那颗 boss；
   现已由 **M53 切片 2** 替换为 active 两行快照（第一行活首领/待领箱、第二行关闭槽，
   见 `M53_HOMEBOSS.md`）；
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

### 4.3 收获的奖励弹窗（A10 已补齐，见 §7.1）

`sc_homestead_harvest` 的尾巴是 `PM_RewardView::readRewardTemplateValue`
（`u8 type` + `u32 packed`，type 1 = 货币/模板）。切片 1/2 未发这段，客户端读不到
就直接返回、不弹奖励窗。A10 在机器行后按 `WriteRewardValue{type=1, value=kGoldItemId,
amount=coin}` 发 5 字节奖励块，`coin = harvest * (100 + add_energy) / 100`；未熟/
空地块拒绝时也带 `{1, 0}` 的零奖励块。

### 4.4 其他

- 信息块里的守护精灵 / 交配字段：A14 前全 0；A14 后由 `homeland.monster_uid /
  mating_times / mating_cool_until / mating_add` 驱动，无守护时仍回 0（§7.5）；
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
再点主城的「种植园」；当时 `cs_homeboss_info 0x3d55` 静默，场景不再崩（M53 切片 1 起
改为合法快照，切片 2 起为 active 两行状态）。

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


---

## 7. 2026-12-18 家园收尾 A10–A14（schema v37）

本轮把 `homeland` 表从 (role_id, stage, win_rate) 扩成一行角色家园状态：
`unlocked`（默认 1）、`monster_uid`、`mating_times`、`mating_cool_until`、
`mating_add`（v36→v37 五条 `ALTER TABLE`，旧行保默认）。`VerticalSlice` 新增
13 条（274 → **287 ×2**），`persistence_check` 新增 phase 37 解锁/迁移、phase 41b
收尾收口共 5 条（185 → **190**，含既有 phase 38/41 的奖励尾巴适配）。

### 7.1 命令总表（帧完整消费）

| 请求 | 应答 | 体 |
|---|---|---|
| `cs_homestead_harvest` 0x4ef5 `{u8 n}` | 0x4ef6 | 24B 机器行 + `u8 type=1, u32 amount` 奖励模板 |
| `cs_homestead_unlock_machine` 0x4ef1 `{u8 n}` | 0x4ef2 | 24B 机器行；失败推 `0x4eec` toast + 空行 |
| `cs_homestead_get_friend_info` 0x4eef `{u32 roleID}` | 0x4ef0 | `u32 roleID + 信息块(37B) + u16 n + n×24B` |
| `cs_homestead_get_friend_log` 0x4f04 `{u32 roleID}` | 0x4f05 | `u32 roleID + u16 n + n×日志行` |
| `cs_homestead_compose_list` 0x4f0b 空 | 0x4f0c | `u16 n + n×{u16 cost, need, get, target}` |
| `cs_homestead_compose` 0x4f09 `{u16 cost, u16 count}` | 0x4f0a | `u8 status`（0 成功 / 1 材料不足 / 2 未知配方） |
| `cs_homestead_change_ger` 0x4efa `{u64 gerUID}` | 0x4efb | `u64` 当前/新守护 uid；非法推 `0x4eec` |
| `cs_homestead_mating` 0x4efc `{u32 targetRoleID}` | 0x4efd | `u8 self matingTimes + u16 rewardCount(0) + u32 target + u32 cool + u8 add` |
| `cs_home_get_friend` 0x5149 `{u32 roleID}` | 0x514a | `u8 stage + u16 n + n×{u32 buildType, u32 level, u32 maxLevel} + u32 friendLevel`（朋友家园左右箭头前置） |
| `cs_home_cirrus_info` 0x5152 `{u32 roleID}` | 0x5153 | `u32 0 + u16 0`（暂无星云模型，返回空列表） |
| 推送 `0x4ef9 sc_homestead_update_machine` | — | 24B 机器行（成熟时 `end_sec` 从绝对时间归一化为 0 后推给在线 owner） |
| 推送 `0x4f06 sc_homestead_sync_mating_cool` | — | `u32 roleID, u32 cool`（成功交配广播所有在线会话） |
| 推送 `0x4f07 sc_homestead_sync_ger` | — | `u32 roleID, u32 typeId, u16 star, u32 skin`（change_ger 广播） |
| 推送 `0x4eec sc_homestead_error` | — | `u8 error`（`getHomeSteadError` 转 toast；错误码见下） |

**错误码**：`2` 非下一块地 / `3` 等级不足 / `4` 钻石不足 / `5` 已解锁 /
`6` 非法地块 / `7` 角色不存在 / `8` 目标无守护精灵 / `9` 交配冷却中 /
`10` 守护精灵 uid 不存在。全部 < 0x10，避开客户端 `getHomeSteadError` 的
`(error & ~2) == 0x10` 特判；错误帧只在请求回包之后入队。

**请求解析**：`cs_homestead_change_ger` 0x4efa 的字段是 `u64`（`0` = 清除守护），
`cs_homestead_mating` 0x4efc 是 `u32 targetRoleID`；所有应答/推送号都是请求 +1
（`0x4eec` 为独立推送，`ResponseCommandFor` 不需要映射）。

### 7.2 A11 地块解锁顺序与 `get_info` 前缀

- `xml/homeland` 六块地：`needLevel` = 25/40/55/70/85/100，`needDiamond` =
  0/200/400/800/1200/2000（第 1 块默认解锁，号 1..6）。
- `WriteHomeInformation` 信息块严格 37B：`string name, u8 energyTimes(剩余加能量),
  u8 matingTimes, u32 matingCool, u8 matingAdd, u16 guardianType, u64 guardianUID,
  u16 guardianStar, u16 guardianLevel, u32 refresh(0), u32 skin(0)`。
- `HomeMachinesOf(catalog, unlocked_count)` 只返回 `number <= unlocked_count` 的行；
  `get_info`/`friend_info` 都只发已解锁前缀（默认只发 1 行，六块全解锁仍只发 6 行，
  不会出现第 7 行）。解锁必须按 `number == unlocked+1` 顺序，成功后
  `diamond -= needDiamond`、`unlocked = number`、`SaveRole`，并 `PushCurrency`。
- `persistence_check` 阶段 37 覆盖：v36 库迁移后旧行默认 `unlocked=1`；
  解锁 2→3→4→5→6（先插非法 4 得 toast 2），DB `diamond=5400, unlocked=6`，
  跨 SIGKILL 后 `get_info` 仍只有 6 行；`vertical_slice` 用 1 级助手验证了等级 3
  与已解锁 5 两种拒绝。

### 7.3 A12 朋友家园（离线角色也能读）

- `ResolveHomeRole(role_id, &optional)` 先查在线 `roles_`，否则用
  `Repository::LoadRoleById` 加载离线 `Role` 到局部对象；`get_friend_info` 与
  `mating` 共用。未知角色回空信息 + `0x4eec` 错误 7。
- `get_friend_info` 回 `u32 roleID` + 37B 信息块 + 该角色已解锁地块行；
  `get_friend_log` 回 `u32 roleID + u16 n + n×日志行`（日志 ring 仍是内存最多 19 行，
  行里 `roleName` = 触发动作的 actor 名字，所以朋友给地主加能量时显示朋友名）。
- `cs_homestead_addenergy` 0x4eff 现在可对朋友地块生效：`ownerRoleID` 解析到朋友
  role，消费 actor 自己的每日 3 次；回复末尾仍是 `u16 0` 奖励列表；未知 owner
  回空机器行（`addEnergy=0`）不扣次数。`friend_info` 看到地块的
  `addEnergy=10 / addEnergyStop` 与朋友自己的 `energyTimes` 独立。
- **行名与持久化**：`HomeLogEntry` 增加 `role_name`；日志仍是内存环（重启清空）。
- **朋友家园面板入口**：`PM_HomeLandManager::cs_home_get_friend 0x5149` 与
  `cs_home_cirrus_info 0x5152` 是左右箭头切好友家园的前置帧。`0x5149` 回
  `u8 stage(=homeland_stage)` + `u16 n` + `n×{u32 buildType(1..8), u32 level, u32 maxLevel}`
  + `u32 friendLevel`（建筑等级 1..8 对应 `xml/homeland` 的 `needLevel`/max 20 等；
  离线朋友也能读）；`0x5152` 当前回 `u32 0 + u16 0`。`ResponseCommandFor` 映射
  `0x5149→0x514A` / `0x5152→0x5153`，`vertical_slice` 新增 A12 前置断言（8 行建筑、
  friendLevel=1、cirrus payload 6B 全零）。

### 7.4 A13 家园合成（64 条可下发配方）

- `xml/ger_compose` 原始 85 行（碎片→精灵），但客户端
  `PM_LayerHomelandCompose::onResetWnd` 对 `cost` 与 `target` 都调用
  `ItemManager::getItemTempleteByID`，要求模板都在 `xml/item/item`。
  过滤后保留 36 行（目标同时存在于 item + general），再补 28 条 mega 碎片配方：
  `7210..7280`（步长 10）→ `7010..7080`（`id-200`）、
  `7801..7820` → `7501..7520`（`id-300`），每条 `need=80, get=1`；
  最终 catalog **64 行**（`[catalog] ger_compose rows=64 (xml + mega)`）。
- `cs_homestead_compose_list 0x4f0b` 逐行发 4×u16：`costTypeID, needNum, getNum,
  targetID`。`cs_homestead_compose 0x4f09 {u16 cost, u16 count}` 同一命令服务
  `PM_LayerHomelandCompose` 与 `PM_NodeGerPieceUnit` 两个面板，回单 `u8 status`：
  `0` 成功、`1` 材料不足/数量非法、`2` 未知配方或目标缺表；成功扣
  `need*count`、目标为精灵时 `PushGersNew`，目标为道具时 `GrantRewards` +
  `PushItems`；均 `SaveRole` 并把数量变化 pre-push。
- 测试：`vertical_slice` 校验 64 条、`4501→5010`（40 个）、`7210→7010` 与
  `7801→7501`（80 个）的 map，以及不足/未知/碎片→道具/碎片→精灵四条分支；
  persistence phase 41b 校验合成结果、背包扣除与新增精灵跨 SIGKILL 保留。

### 7.5 A14 守护精灵与交配

- `cs_homestead_change_ger 0x4efa`：`u64` uid；`0` 清除守护；非 0 但不在自己
  `gers` 中 → toast 10、回当前 uid；成功写 `homeland.monster_uid = uid`、
  `SaveRole`，推 `0x4f07 {u32 roleID, u32 typeId, u16 star, u32 skin=0}` 给所有在线
  会话。`WriteHomeInformation` 读 `homeland_monster_uid` 对应的 Ger，填
  `type/uid/star/level`；无守护时全 0。
- `cs_homestead_mating 0x4efc {u32 targetRoleID}`：目标必须存在、有守护精灵、
  `mating_cool_until <= now`；否则 `0x4eec` 错误 7/8/9、回显 self 当前 times
  与 target cool/add。成功：self `mating_times++`（u8 上限 255），target
  `mating_cool_until = now + 3600`、`mating_add = 10`（10% 加成），两边 `SaveRole`，
  广播 `0x4f06 {u32 target, u32 cool}`；回包 `u8 times, u16 0, u32 target,
  u32 cool, u8 add`。冷却内再次交配拒绝且状态不变。
- `PM_HomeSteadInformation` 读序与 `write` 对齐；`0x4f06/0x4f07/0x4eec` 已加入
  `vertical_slice` 客户端推送缓冲表，所以测试能断言 `0x4f07` 字段与 toast 码。

### 7.6 成熟判定归一化（真机验收暴露）

`PM_HomeSteadMachine::isMature @0x13f9fac` 的判据是 `endSecond == 0 && seed != 0 &&
harvest != 0`，不是 `endSecond <= serverTime`；`isGrowning` 则是 `seed != 0 &&
serverTime < endSecond`。服务端原来一直把 `seed != 0` 的行走 `end_sec` 绝对时间，
地块到期后客户端既不走生长动画也不进成熟态，`PM_NodeHomeLandPlants::onMachineClicked`
只会打开机器信息，**永远不发 `cs_homestead_harvest`**（真机点在 100% 进度地块上无任何
harvest 帧）。

**修复**（`world.hpp` `kScHomesteadUpdateMachine = 0x4EF9` + `SettleHomesteadRipe`，
`world.cpp` `HomesteadMachineForWire`）：
- 构造 `get_info` / `get_friend_info` / seeding 拒绝行 / harvest 拒绝行 / 朋友信息时统一
  归一化：`seed_item != 0 && end_sec != 0 && end_sec <= now` 则发 `endSecond = 0`，所以
  重进场景也显示可收；数据库内的绝对 `end_sec` 在成熟前保持不变（仍能算生长进度）。
- TickLoop 每个 tick 调 `SettleHomesteadRipe(now)`：到期机器把 DB `end_sec` 清 0、
  `homeland_machines_dirty` + `SaveRole`，按行构造 24B 机器行，通过每 socket 的
  `TimedPushWriter`（持锁 `try_to_lock`，不会和回包交错）推 `0x4ef9
  sc_homestead_update_machine`，并打印 `[world] homestead ripe role=… machine=…`。
  客户端 `PM_LayerHomeLandMain` 构造里已注册 `0x4ef9` →
  `PM_LayerHomeLandMain::sc_homestead_update_machine @0x16f7adc` →
  `updateMachineWithSerBuffer`，地里会即时切成可收状态；点击后发 `0x4ef5` 拿
  `0x4ef6` 的 24B 行 + 奖励块。
- **断言**：`persistence_check` phase 41a（2 条）把已种下的 `end_sec` 在服务端停止时
  改到过去，重启后要求收到 timed `0x4ef9` push（`end=0`）、DB `end_sec=0`、
  `get_info` 行 `end=0`、`cs_homestead_harvest` 支付奖励模板 amount 并清空。基线条数
  更新为 **vs 287 ×2 / pc 192**。

### 7.7 收尾断言与基线

- `tools/vertical_slice.py`：**274 → 287 ×2**，新增 13 条覆盖 A10 奖励模板、
  A11 解锁拒绝、A12 朋友信息/地块/日志/加能量、A13 64 条合成表与四分支、
  A14 守护变更/推送/交配/冷却拒绝，以及 A12 朋友家园 `0x5149`/`0x5152`。
- `tools/persistence_check.py`：**185 → 192**（新增 phase 41a 成熟归一化 2 条），`SCHEMA_VERSION=37`；阶段 37 加
  六块解锁跨 SIGKILL + v36→v37 迁移（旧 homeland 行保留、五列补默认）；
  阶段 41b 加守护/合成/交配跨 SIGKILL（主/朋友 homeland 行、5010 精灵、7010 背包、
  `mating_cool_until` 与 `mating_add` 全保留）。
- 基线：build / `--self-test` / `ctest 1/1` 全绿；`vertical_slice` **287 ×2**；
  `persistence_check` **192**。

### 7.8 真机验收（2026-12-18，A10–A14 原面板）

环境：`data/pkq.db` 保留验收态（schema v37，role 1 `homeland.unlocked=2`；
role 2 = guest_3 `unlocked=1`；12381 服务端为当前 build），全程无 frida 注入回包。

- **A11 解锁**：种植园 `tap 798 1605` → `PM_LayerUnLockMachineRemind` 确定 `(362,1452)`，
  日志 `homestead unlock role=1 machine=2 level=40/200 diamond=2 left=13782`，
  DB `unlocked=2`；截图 `artifacts/a11_unlock_click_20261218.png`、
  `a11_unlocked_plot2_20261218.png`。
- **A10 播种/成熟/收获**：选种「种植」`(480,1350)` 播 30005（`homestead seeding`
  end=now+120）；到期 tick `homestead ripe` 清 DB `end_sec=0` 并推 `0x4ef9`；
  点地块 `cs_homestead_harvest`→`0x4ef6`，日志 `harvest coin=10137 badge=60 bonus=0%`
  （四次：gold 53145063→53155200→53165337→53175474，不暴击时 coin=harvest），UI 生成
  `PM_HomeLandHarvestEffect`（内含 `CCLabelTTF "10.13千"`，即 30005 金豆收获文案）；
  截图 `a10_ripe_plot2_20261218.png`、`a10_ripe_plot1_20261218.png`、
  `a10_plot2_seeded_20261218.png`、`a10_home_after_restart_20261218.png`。
- **A12 朋友家园**：自家种植园右上箭头 `(1026,691)` → 先发 `0x5149`/`0x5152`
  （`home get friend role=1 target=2 builds=8 level=50`、`home cirrus info rows=0`）
  再 `0x4eef`，标题切为「guest_3的种植园」，`PM_NodeHomeLandPet` 显示守护
  「妙蛙种子 +5」；点朋友地块 `(310,1601)` 打开 `PM_LayerMachineInformation`，
  进度 51.09% / 基础产量 10.13千 / 守护加成 5% / 成熟倒计时等。
  截图 `a12_friend_home_20261218.png`、`a12_friend_machine_20261218.png`。
  注：`PM_LayerMachineInformation::updateButton` 把加能量按钮 `+0x270` 直接
  `setVisible(0)`，该面板上未能点出朋友加能量；协议级已由 vs/pc 覆盖。
- **A13 家园合成**：主城底栏背包 `(282,2119)` → `PM_LayerMixPackage` 道具 tab 选
  「水系键石碎片」7210 → 合成面板 `PM_LayerHomelandCompose`（80 个合成 1 个）按
  「合成」→ `0x4f09 in=4B -> out=1B`、`homestead compose cost=7210 x1 -> item 7010`，
  pre-push `0x297b`/`0x2975`，DB 7210 清零、7010=1（`a13_compose_panel_20261218.png`、
  `a13_compose_mega_done_20261218.png`）。精灵碎片 tab 选「雪童子碎片」4501（40 个）
  按「合成」→ `homestead compose cost=4501 x1 -> ger 5010`，pre-push `0x28ea out=88B`，
  DB 4501 清零并新增 `ger(5010, star5)`；截图 `a13_select4501_20261218.png`、
  `a13_compose_ger_done_20261218.png`。
- **A14 守护/交配**：`tap 540 1278` 选守护 uid=126（`0x4efa`→`0x4efb` + `0x4f07`）；
  朋友家园 `PM_LayerMatingRemind` 确定 → `0x4efc`→`0x4efd` + `0x4f06`，
  日志 `homestead mating role=1 target=2 guardian=5020 times=1 cool=1797594387 add=10`，
  DB `homeland(1).mating_times=1`、`homeland(2)` 冷却/加成写入，朋友面板「冷却中」
  可见、「可进行基因融合」隐藏；截图 `a14_mating_confirm_20261218.png`、
  `a14_mating_result_20261218.png`。
