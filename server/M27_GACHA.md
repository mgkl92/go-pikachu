# M27 扭蛋 / 宝箱商店（TK_ShopManager，功能类型 68）

> 状态：2026-12-17 切片 1 落地（协议级 + 持久化断言全绿）。主城「扭蛋」入口在
> 真机已能看到 `PM_LayerNewEgg` 面板（`gui_main_gashapon.ccbi` 的 `(428,970)` 打开，
> 精灵球「购买1次」按钮在 `(920,1040)`），客户端发出的就是本轮实现的五条命令。
> 真机 L2 的原面板点击闭环仍待补（§6）。

## 1. 目标与边界

**目标**：把原客户端扭蛋面板会发的五条命令从零值桩换成真实 handler，并让
抽到的精灵 / 装备进入背包与存档、每日免费次数跨重启和跨天正确。

本轮实现：

| 命令 | 方向 | 作用 |
|---|---|---|
| `cs_box_shop_info` 0x2EE7 → `sc_box_shop_info` 0x2EE8 | 查询 | 三张卡片的 id 与单抽/十连钻石价 |
| `cs_box_get_spirit_equip_count` 0x2EEB → 0x2EEC | 查询 | 九个数：三层卡各自的 `needCallTimes` 与货币道具 id / 数量 |
| `cs_box_free_info` 0x2EEF → 0x2EF0 | 查询 | 八个 u8：三层各自的每日免费已用次数 + 两个上限 |
| `cs_box_free_open` 0x2EF1 → `sc_box_free_open` 0x2EF2 | 写 | 用一次每日免费抽卡；发奖并落库 |
| `cs_box_shop` 0x2EE3 → `sc_box_shop` 0x2EE4 | 写 | 付费单抽 / 十连：物品抽扣货币道具，钻石抽扣钻石 |

**本轮不做**（`TK_ShopBoxTemplete` 目录下仍为桩）：

* `cs_box_item` 0x2EE1 / `cs_box_item_multi` 0x2EED（宝箱详情 / 一键开箱）
* `cs_box_shopboxdtl` 0x2EF4（转盘/箱子的具体奖池展示）
* 原版精确概率表：客户端资源里没有可直接读的概率列，见 §4「权重」。

## 2. 线上布局（反编译依据）

### 2.1 `sc_box_shop_info` @0x1f61e60

```
u16 count
count × {
  u16 id              24001 精灵 / 24002 精灵装备 / 24100 训练师装备
  u32 cost1           单抽钻石价（表 400）
  u32 cost10          十连钻石价（表 4000）
  u8  isOpenActivity  1 = 卡片开放
  u32 discount        0
  u32 endtime         0 = 无倒计时
}
```

### 2.2 `sc_box_get_spirit_equip_count` @0x1f62144

客户端要求正好 3 个 `TK_ShopBoxTemplete`（`count != 3` 会提前返回），九个 u32
的顺序不是逐层三连，而是：

```
needCallTimes[0], needCallTimes[1],
itemID[0], itemCount[0],
itemID[1], itemCount[1],
needCallTimes[2], itemID[2], itemCount[2]
```

服务端发 `1, 1, 20001, 1, 20002, 1, 1, 20039, 1`（精灵球 / 装备神石 / 能量陀螺，
每抽 1 个；玩家实际持有量由客户端 `ItemManager` 自己读）。

### 2.3 `sc_box_free_info` @0x1f64e78

八个 u8，顺序：

```
gerTime1, gerTime2, itemTime1, itemTime2, trainerTime1, trainerTime2,
itemfreeTimeMax, buyfreeTimeMax
```

`Time1` = 物品抽已用次数，`Time2` = 钻石抽已用次数；上限固定为
`itemfreeTimeMax = 5`、`buyfreeTimeMax = 1`。客户端用 `Max - Time` 判断显示免费还是购买。

### 2.4 抽卡回包（`sc_box_shop` / `sc_box_free_open` 同形）

```
u8 status            1 = 成功；其它 = 错误码（0x2EF2 / 0x2EE4）
u16 count            本次抽数（free_open 恒 1；shop 单抽 1 / 十连 10）
count × { u8 type, u32 value }
```

`type` 沿用 `TK_ShopManager::sc_box_shop` 的 `RewardTempleteValue` 分支：

| type | 含义 | value |
|---|---|---|
| 1..5 | 客户端硬编码货币道具（0x4e27/0x4e28/0x4e26/0x4e25/0x4e24） | 数量 |
| 6 | 道具 | `(itemId << 16) | count` |
| 7 | 精灵 | `(gerTypeId << 16) | count` |

服务端只发 6 和 7。

### 2.5 请求体

* `cs_box_free_open`：`u8 freeId`。`1/2/100` = 三层物品免费抽；`11/12/110` =
  三层钻石免费抽（`PM_NodeNewEgg::onClick1` 按层 `+1/+2/+100`，钻石模式再 `+10`）。
* `cs_box_shop`：`u32 boxId, u8 mode`（客户端在 `boxId == 0x5DC3(24003)` 时先重映射为
  `0x5E24(24100)`）。
  * `mode 0` 物品单抽（扣 1 个对应货币道具）
  * `mode 1` 钻石单抽（扣 `cost1`）
  * `mode 2` 钻石十连（扣 `cost10`）
  * `mode 4` 物品十连（扣 10 个对应货币道具）
* 状态码：`1` 成功 / `2` 免费次数用完 / `3` 钻石不足 / `4` 箱子或模式非法 /
  `5` 物品货币不足。

## 3. 数据表与目录

* `xml/shop/box`：4 行（24001..24004），全部 `cost1=400 / cost10=4000`。客户端三张卡用
  24001 / 24002 / 24100；24100 不在表里，所以服务端对缺失行回退到 400/4000。
  `Catalog` 新增 `ShopBoxProto`、`FindShopBox`。
* `xml/item/item`：2.3 MB，`Catalog` 新增 `ItemProto{id,type,star,name}`,
  `FindItem`, `ItemsOfType`。用途：
  * 层 1 精灵装备：`Type 50..55`（武器/手套/圣衣/眼镜/战靴/手环）
  * 层 2 训练师装备：`Type 94/95`（钥石/纯晶）
* `xml/general`：2387 只精灵，按 `<general>` 的 `star` 与 `is_light` 组精灵奖池。
* 宝箱 id 与 `xml/item` 24001–24003 重名（Type 19 聊天表情）——服务端只把宝箱 id
  当卡片层号的键，**不从 `xml/item` 查宝箱**；奖励元数据才查 `xml/item`。

## 4. 服务端模型

### 4.1 三层与货币

| 层 | box id | 货币道具 | 免费键（物品/钻石） |
|---|---|---|---|
| 0 精灵 | 24001 | 20001 精灵球 | `role_daily` 8 / 9 |
| 1 精灵装备 | 24002 | 20002 装备神石 | 10 / 11 |
| 2 训练师装备 | 24100（接受 24003） | 20039 能量陀螺 | 12 / 13 |

免费次数写入现有 `role_daily`（schema v24 已存在，**无 schema 变更，仍 v35**），
跨天读取为 0 自动重置；`AddDailyCounter` 后 `SaveRole` 落盘。钻石付费同时记
`kDailySpendDiamond`（`145`）并 `PushTaskChange`。

### 4.2 奖池与权重（自建模型，非原版表）

客户端没有暴露概率表，本服按层 + 星级 + 是否钻石抽自定权重；同一账号同一天同一箱
同模式用确定性 `mt19937_64` seed（role × day × box × mode × 已有精灵数 / 免费已用次数），
重启后同状态可复现。

* 层 0 精灵：
  * 物品抽：3★ 70 / 4★ 25 / 5★ 5
  * 钻石抽：4★ 75 / 5★ 25
  * 排除 `is_light`；池空时降级发 20001 精灵球。
* 层 1 精灵装备：
  * 物品抽：2★ 25 / 3★ 35 / 4★ 25 / 5★ 10 / 6★ 5
  * 钻石抽：4★ 30 / 5★ 40 / 6★ 20 / 7★ 10
* 层 2 训练师装备：
  * 物品抽：4★ 35 / 5★ 35 / 6★ 20 / 7★ 10
  * 钻石抽：5★ 35 / 6★ 35 / 7★ 30
* 装备按星级过滤 `Type 50..55` / `94/95`，若某星段为空则放宽星级；仍空则降级发
  对应货币道具。
* 抽到的精灵直接 push 进 `role->gers`，装备/货币走 `GrantRewards`，再 `PushItems` /
  `PushItemCounts` / `PushCurrency`。

### 4.3 概率来源复查（2026-12-17）

结论：**客户端资产里没有原版扭蛋概率表；概率是服务端下发/计算的。**

已排查：

* 解密后的 `decoded_xb/` 全部 1033 张表逐表扫字段名/表名，无 `shop/box` 的
  概率或权重列；`xml/shop/box` 只有 `id/cost1/cost10` 四行。
* APK 内 `assets/xml/` 共 1033 个 `.xb`，与已解密表一一对应，没有额外概率配置。
* `xml/new_summon` / `xml/new_summon2` 只有三张卡的贴图/动画资源名（`type 1/2/3`、
  `unitsummon 1001..3003`），不含概率。
* 易混淆的 `happyland/general`（`ger_weight`）与 `happyland/ball`
  （`ball_probability`）属于**捕捉乐园**的刷新权重/精灵球捕捉系数，不是扭蛋。
  `candy_weight`、`item/RandomCombine` 分别是糖豆/随机合成的价格或权重，也与
  扭蛋无关。
* 客户端确实有一套「概率公示」逻辑，但数据来自服务端：
  `PM_RateManager` 发 `cs_rate_info 0x5B69 → sc_rate_info 0x5B6B`（类别列表）、
  `cs_rate_class 0x5B6C → sc_rate_class 0x5B6F`（某类别的组与概率行）、
  `cs_rate_search 0x5B70 → sc_rate_search 0x5B71`（搜索）。
  `sc_rate_class` 每组行直接携带 `u16 probability`（`PM_NodeRateItemUnit::onResetWnd`
  按 `prob * 0.01` 拼成 `%g%%`，即万分比）与 `u8` 类型（1=道具，否则精灵）。
  主城 `PM_NodeRateEntrance` 只是请求入口，不是本地表。

因此在**没有官方服、也没有历史抓包/服务端配置**的情况下，无法从现有客户端
资产恢复原版扭蛋的精确概率；只能保留 §4.2 的自建权重，或后续按 `PM_RateManager`
的三条协议把本服自建概率做成可查询的「概率公示」面板。若日后拿到老服务端配置
或官方公示文本，再替换权重即可，抽卡协议不变。

## 5. 验收

* 基线：`cmake --build` / `--self-test` / `ctest` 全绿；`vertical_slice` **266 条 ×2**
  同一 db 两账号全绿；`persistence_check` **183 条**全绿（含新增 phase 47）。
* `vertical_slice` 第 32 节新增 10 条断言：
  1. `cs_box_shop_info` 三卡顺序/价格 (`24001/24002/24100`, 400/4000)
  2. `cs_box_get_spirit_equip_count` 九个数
  3. `cs_box_free_info` 初始 `[0,0,0,0,0,0,5,1]`
  4. 精灵物品免费 5 次（3–5★）→ 第 6 次 status 2
  5. 精灵钻石免费 1 次（4–5★）→ 第 2 次 status 2
  6. 装备/训练师两层免费各 1 次且独立计数
  7. 无货币物品抽 status 5
  8. 物品单抽/十连扣 1/10 精灵球并各发 1/10 精灵
  9. 钻石单抽/十连扣 400/4000 并各发 1/10 装备道具
  10. 钻石不足 status 3（把余钻用十连压到 <400 后单抽）、未知箱/模式 status 4
* `persistence_check` phase 47：
  * 免费计数 `[0..]->[1,1,1,0,1,0,5,1]` 跨 SIGKILL；
  * 两次免费精灵抽让 `ger` 数 +2 跨 SIGKILL；
  * 邮件发放 20039 后付费训练师装备物品抽扣 1 个能量陀螺、奖励装备入包并跨 SIGKILL。
* 协议级实测记录见 `NEXT_STEP.md` 2026-12-17 扭蛋/宝箱商店条目。

## 6. 遗留

1. **真机 L2**：当前只有协议级断言；需用 `tools/frida_box_shop_result.py` 或主城
   `扭蛋` 原面板在连真服务端时点三卡与免费按钮验证 UI。
2. **剩余命令**：`cs_box_item` 0x2EE1、`cs_box_item_multi` 0x2EED、`cs_box_shopboxdtl`
   0x2EF4（`TK_ShopBoxTemplete` 下有反编译参考）。
3. **原版概率**：已复查客户端全部 1033 张表与 APK 资产，无扭蛋概率表；客户端的
   概率公示面板（`PM_RateManager`：`0x5B69/0x5B6C/0x5B70`）也是从服务端收
   `u16 probability` 万分比，故没有官方服/历史抓包/服务端配置时无法还原精确值。
   未来拿到旧配置再替换 `BoxStarForDraw` 权重即可，协议不变。
4. **入口**：主城扭蛋按钮真机已能打开面板（Q1），但 `PM_LayerNewEgg` 点抽的完整
   闭环还需在连接真服务端时复验。
