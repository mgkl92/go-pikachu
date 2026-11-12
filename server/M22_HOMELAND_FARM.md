# M22 家园种植（PM_HomeLandInterface 0x4eed 家族，`xml/homeland`）

> 状态：**批 4 的第二个自建模块，切片 1（`cs_homestead_get_info` 0x4eed /
> `cs_homestead_seeding` 0x4ef7 / `cs_homestead_harvest` 0x4ef5 /
> `cs_homestead_uproot_seed` 0x4ef3）已落地**，schema **v30**（`homeland_machine`）。
> 协议级断言：`tools/vertical_slice.py` 28c–28e（六条）、
> `tools/persistence_check.py` phase 38（三条）。
> 客户端入口是自建面板 `tools/frida_module_host.py --module farm`
> （`tools/modules/farm.json`），屏幕规格见 `CLIENT_HARNESS.md` §11。
> **真机渲染未验**（原因见 §4.2）：0x4eee 只派发给活着的家园场景，本轮没能进入家园。

---

## 1. 目标与边界

**目标**：家园六个地块能「种下去 → 到点成熟 → 收获拿钱 → 拔苗」。这是批 4 里
最接近「一屏能玩」的循环。

**做**：

- `cs_homestead_get_info` 0x4eed：角色信息 + 六个地块；
- `cs_homestead_seeding` 0x4ef7：扣种子、写开始/结束时间、算产量；
- `cs_homestead_harvest` 0x4ef5：熟了才给钱（金币 + 徽章），给完清空地块；
- `cs_homestead_uproot_seed` 0x4ef3：拔苗（不退种子）。

**不做（本切片）**：

- 机器解锁 `cs_homestead_unlock_machine` 0x4ef1（钻石买地）；
- 加能量 `cs_homestead_addenergy` 0x4eff、日志 `cs_homestead_get_log` 0x4f02；
- 守护精灵 / 交配（0x4ef9、0x4efb 一串）：信息块里全填 0；
- 朋友家园、基因融合、合成（0x4f05…）。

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
  OnHomesteadUproot`，`ResponseCommandFor` 加四条（都是 +1，和宝典不一样）。

**错误处理**：这三个动作**没有错误命令**（客户端没有 `sc_homestead_error` 的
switch 分支），所以拒绝时是把**当前那一行**原样回一遍——客户端 `updateMachineData`
按机器号就地合并，等于「状态没变」，不会出现客户端与服务器漂移。

---

## 4. 残余与已知取舍

### 4.1 地块解锁没做

`cs_homestead_unlock_machine` 0x4ef1（`u8 machine`，价格 = 表的 `needDiamond`）
没实现，所以六块地把全部下发、全部可种。真要让 `needLevel`/钻石生效，
得同时补 0x4ef1 的回复（它也是「一行机器」形状）和 `PM_LayerMachineInformation`
的费用展示。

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

### 4.3 收获的奖励弹窗

`sc_homestead_harvest` 的尾巴是 `PM_RewardView::readRewardTemplateValue`
（`u8 type` + `u32 packed`，type 2 = 道具、7 = 模板）。本服务端**不发**这段：
客户端的读法第一件事是 `ReadUINT8`，读不到就直接 `goto` 返回，所以弹窗不出现，
而金币/徽章已经在服务端结算并用 `PushCurrency` 推了。要弹窗得再补这段打包。

### 4.4 其他

- 信息块里的守护精灵 / 交配字段全 0：本服没有「放精灵到家园」这套玩法，
  客户端会按「没有守护精灵」画（`TK_GerManager::setGerInHomeLand(0, false)`）；
- `product_times` 固定 1（一次成熟一次收获），`add_energy` 恒 0（加能量没做）；
- 拔苗不退种子（和客户端「拔苗」语义一致）；
- 收获给的徽章字段是 `role->badge`，和客户端顶栏徽章同源。

---

## 5. 验收

### 5.1 协议级（`tools/vertical_slice.py` 28c–28e，共 6 条）

```
[PASS] cs_homestead_get_info answers the role and its six empty plots
[PASS] cs_homestead_seeding plants a seed and consumes it
[PASS] cs_homestead_get_info reports the plot that was just seeded
[PASS] cs_homestead_seeding refuses a plot that is already growing
[PASS] cs_homestead_harvest refuses a plot that is not ripe yet
[PASS] cs_homestead_uproot_seed empties the plot and get_info follows
```

基线：`vertical_slice` **191 ×2**（原 185 + 6）。

### 5.2 持久化（`tools/persistence_check.py` phase 38，共 3 条）

```
[PASS] cs_homestead_seeding writes the plot to homeland_machine
[PASS] a ripe plot from the db pays its harvest and empties itself
[PASS] the harvested plot stays empty and the coins stay paid after a restart
```

基线：`persistence_check` **153**（原 150 + 3），schema **v30**。

### 5.3 真机（部分，见 §4.2）

```
[net] session 13 cmd=0x4eed in=0B -> out=185B
[world] homestead info role=1 level=50 machines=6 1:- 2:- 3:- 4:- 5:- 6:-
```

面板侧 `tools/frida_module_host.py --module farm --press info` 打印 `> 0x4eed sent`，
服务端按上表回包；`--expect homestead_info` 因为场景未创建而不会出现（§4.2）。

---

## 6. 复现

```bash
# 协议 + 持久化
rm -f /tmp/vs.db*; ./build/pkq-server --port 12410 --db /tmp/vs.db &
python3 tools/vertical_slice.py 12410 farma     # 191 PASS
python3 tools/vertical_slice.py 12410 farmb     # 191 PASS
python3 tools/persistence_check.py --port 12411 --db /tmp/pc.db --account pcfarm  # 153 PASS

# 真机（客户端在跑）
export PATH="$HOME/android-sdk/platform-tools:$PATH"
~/pkq-venv/bin/python -u tools/frida_module_host.py --module farm --press seed \
    --expect homestead_seeding --screenshot /tmp/farm.png
```

种子的来源：`xml/homeland` 的 5 个 `typeid` 是普通背包道具，测试里用
`mail_grant(..., 30005, 3)` 发，真机上可以直接写 `item` 表。
