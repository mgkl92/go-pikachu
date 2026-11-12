# M21 家园主城（PM_HomeLandManager，`xml/buildings_up_level`）

> 状态：**批 4 的第一个自建模块，切片 1（`cs_home_info` 0x5141 / `cs_home_build`
> 0x5143）已落地并真机验**，schema **v29**（`homeland` + `homeland_build`）。
> 客户端入口是自建面板 `tools/frida_module_host.py --module home`
> （`tools/modules/home.json`），屏幕规格见 `CLIENT_HARNESS.md` §10。
> 协议级断言在 `tools/vertical_slice.py` 28a/28b/28c 与
> `tools/persistence_check.py` phase 37（三条）。
> **它同时是第一块「服务端数据驱动原生 UI」的模块**：真机主城里的 `商店 LV.1`
> 就是 `cs_home_info` 下发的 level 渲染出来的（§5.2）。

---

## 1. 目标与边界

**目标**：主城里那圈建筑（行政大厅 / 商店 / 扭蛋 / 合成炉 / 种植园 / 魔藤 /
任务大厅 / 时空要塞）有等级、能升级、重启后还在。

**不做（本切片）**：

- 家园的机器/种植/偷取（那是 `PM_HomeLandInterface` 0x4eed 家族，另一套表
  `xml/homeland`，**已在下一个模块交付**：`M22_HOMELAND_FARM.md`，schema v30）；
- 家园任务（0x514b `cs_home_task_info` / 0x514d `cs_home_task_operate`）；
- 朋友家园（0x5149 `cs_home_get_friend`）；
- 阶段（stage）推进：服务端固定 1，客户端只拿它当自己表格的下标（§4.1）。

---

## 2. 反编译结论

### 2.1 `cs_home_info` 0x5141 → `sc_home_info` 0x5142

```bash
python3 tools/proto_extract.py --code ../reverse/code --cmd 0x5141
# 20801 -> expects 20802 (+1)，空体
# callers: PM_NodeFunctionShow::onFunctionClick_common, TK_SceneLoading::initDataOnFrame
```

`sc_home_info @0x13f5378`（1236 字节）读序：

```cpp
SerBuffer::ReadUINT8(&stage);            // -> manager+0x7c 和 +0x70（getLastStage / getNowState 的下标）
SerBuffer::ReadUINT16(&n);               // -> 清空 +0x18 的 CCArray，然后 n 行
for (i < n) {
  ReadUINT32(&build_type);               // 服务端 id，经 getLocalBuildTypeByServerBuildType 映射
  ReadUINT32(&cur_level);                // -> PM_ServerBuildLevelData::setCurLevel
  ReadUINT32(&max_level);                // -> setMaxLevel
}
ReadUINT32(&need_dounty_win_rate);       // -> manager+0x88
```

**关键点**：客户端按行「先读 type，再在数组里找同 type 的行，只有找到才继续读 cur/max」。
所以服务端**只能发客户端认识的 type**，否则第二行开始整帧错位。

### 2.2 服务端 id ↔ 客户端 id

`getLocalBuildTypeByServerBuildType @0x13f4xxx` 是 `rodata 0x2380d60` 的 8 项查表
（Ghidra 地址减去 imageBase 0x100000 得到文件偏移，直接 dump 出来的）：

| 服务端 id | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|
| 客户端 id | 713 | 805 | 716 | 804 | 801 | 109 | 103 | 708 |
| 名字 | 任务大厅 | 种植园 | 魔藤 | 行政大厅 | 扭蛋 | 商店 | 合成炉 | 时空要塞 |

`xml/buildings_up_level` 里每个 `<building type=…>` 带一整串 `<build_level level=…>`，
**等级数就是客户端能画的图标数**（每级一张 `gui_administration_*`），八座各 20 级。
表的 `desc1/desc2` 是加成说明（`攻击+%.0f%%` 之类），数值由客户端按等级插值，
服务端只需要给 `cur/max`。

### 2.3 `cs_home_build` 0x5143 → `sc_home_build` 0x5144

`cs_home_build(int buildType)`（`WriteUINT32`，单个服务端 id）→ `sc_home_build @0x13f5bf8`：

```
u8 result
  1 -> u16 n ; n × {u32 type, u32 curLevel, u32 maxLevel}   // 只更新被改的那几座
  2 / 3 / 其它 -> 客户端只弹自己的提示文案
```

客户端收到 1 之后是「按 type 在本地数组里找，然后 setCurLevel/setMaxLevel」，
所以只需要回被改的那一座。

---

## 3. 服务端模型

- 表：`homeland(role_id PRIMARY KEY, stage, win_rate)` +
  `homeland_build(role_id, build_type, level, PRIMARY KEY(role_id, build_type))`。
  没有行 = 等级 0（未建造）。
- `stage` 固定 1；`win_rate`（悬赏胜率需求）固定 0 —— 客户端只把它显示在
  `PM_NodeHomeLandUpdateNeed` 那一行。
- `maxLevel` = `xml/buildings_up_level` 里该建筑的 `build_level` 行数（20）。
- 造价是**本服自己的阶梯**：`kHomeBuildGoldPerLevel(5000) × (当前等级 + 1)` 金币。
  价格表在客户端（`PM_MainOperateManager::getBuildLevelUpConfig`），服务端不复刻。
- 结果码：1 = 成功（跟一行），2 = 金币不足，3 = 已满级。
- 存档走 `SaveRole` 的同一个事务（`homeland_dirty`），和 `handbook_claim` 一个路子。

---

## 4. 残余与已知取舍

1. **stage 恒 1**：`getNowState()` 拿它当客户端表格下标（`array[stage-1]`），
   而那张表是客户端自己的；服务端没有阶段玩法，发 1 最安全。
2. **没有「建造中」**：客户端有升级耗时/加速的概念（`PM_MainOperateManager`），
   本服直接瞬时完成。
3. **加成不生效**：`desc1/desc2` 的加成（攻击/金币/扭蛋暴击…）没有接进
   `battle.cpp`/掉落，只有等级数字。
4. **商店等级没有接进商店价格**：`sc_home_info` 里 type 6（商店, local 109）那段
   客户端会按等级重算商品价格，本服的商品价格仍然是固定表。

---

## 5. 验收

### 5.1 协议级

- **28a**：`0x5141` 回 stage >= 1、8 行且 type 正好 1..8、每行 `max == 20`、
  `0 <= level <= max`、`winRate == 0`；
- **28b**：先领 10 万金币邮件，再 `0x5143 type=4` 两次 —— 各回 `result 1` + 一行
  `(4, N+1, 20)` / `(4, N+2, 20)`，金币各扣 `5000×(N+1)` / `5000×(N+2)`；
- **28c**：再 `0x5141`，type 4 的 level 与刚买的一致。

基线：`vertical_slice` **185 条 ×2**、`persistence_check` **150 条**（新增 phase 37）。

### 5.2 持久化 / 重启

`persistence_check` phase 37（服务停着的时候用 SQL 种数据，保证读的是 DB）：

1. 种 `homeland(stage=3, win_rate=42)` + `homeland_build(1→2级, 4→7级)`；
2. 起服登录：`0x5142` 回 `stage 3 / win_rate 42 / {1:2, 4:7, 其余 0}`；
3. `0x5143 type=4` → `result 1`、行 `(4, 8)`；
4. 查库 `homeland_build.level == 8`；SIGKILL 重启后再查 `0x5142`，仍是 8。

### 5.3 真机（2026-11-13 00:0x，`data/pkq.db` 迁到 v29）

| 动作 | 结果 |
|---|---|
| 加载 | `cmd=0x5141 in=0B -> out=103B`（`TK_SceneLoading::initDataOnFrame` 就发了） |
| 自建面板 `--press info` | `<home_info 103B 01 00 08 … stage=1 count=8 type=1 level=0 max=20 … winRate=0>` |
| `--press build`（payload `00000004` 行政大厅） | `<home_build 15B 01 00 01 00 00 00 04 00 00 00 01 00 00 00 14 result=1>`，金币 42764615 → 42759615 |
| 再 `--press info` | type 4 变成 `level=1 max=20` |
| 查库 | `homeland=(1,1,0)`、`homeland_build=(1,4,1)` |
| 重开客户端后看主城 | **`商店 LV.1`**（之前 `LV.0`），扭蛋仍 `LV.0` —— 原生主城 UI 读的就是本帧 |

---

## 6. 复现

```bash
cmake --build build -j && ./build/pkq-server --self-test && ctest --test-dir build
rm -f /tmp/pkq-home.db && ./build/pkq-server --port 12397 --db /tmp/pkq-home.db &
python3 tools/vertical_slice.py 12397 hm1          # 185 条
python3 tools/persistence_check.py --db /tmp/pkq-home2.db   # 150 条，含 phase 37

# 真机（客户端在跑）
pkill -f "pkq-server --port 12381" && bash tools/m5_launch.sh
~/pkq-venv/bin/python -u tools/frida_module_host.py --module home --press info
~/pkq-venv/bin/python -u tools/frida_module_host.py --module home --press build
~/pkq-venv/bin/python -u tools/frida_module_host.py --module home \
    --fire 5143:5144:00000006            # 直接买 商店（服务端 id 6），不用按钮
```
