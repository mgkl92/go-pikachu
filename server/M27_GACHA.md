# M27 扭蛋 / 宝箱商店（TK_ShopManager，功能类型 68）

> 状态：2026-12-17 切片 1 落地（协议级 + 持久化断言全绿），同日完成 A1 真机原面板
> 点击闭环验收（§6）。主城「扭蛋」入口在 `(428,970)` 打开 `PM_LayerNewEgg`，
> 精灵球「购买1次」在 `(918,1019)`/原按钮 `(920,1040)`，客户端发出的五条命令均由
> 服务端真 handler 应答。
> 2026-12-18 切片 2 落地（`cs_box_item` / `cs_box_item_multi` / `cs_box_shopboxdtl`），
> 同日完成 arm64 真机原面板/原按钮验收（§6 第 5 条）；schema 仍 v37。
> 2026-12-20 切片 3（legacy 4 条）落地：`cs_box_shop_view` 0x2EF6、
> `cs_box_shop_refresh` 0x2EF8、`cs_box_shop_get` 0x2EFA、`cs_box_free_get` 0x2EFC
> 全部改为真实 handler。原 `PM_LayerCardBoxShop` 在本客户端是死 UI（§7.2 证据），
> 本轮按协议级 + 持久化断言覆盖，无 schema 变更（仍 v44）。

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
| `cs_box_item` 0x2EE1 → `sc_box_item` 0x2EE2 | 写 | 单开一个礼盒（`xml/item` Type 24）并发奖 |
| `cs_box_item_multi` 0x2EED → `sc_box_item_multi` 0x2EEE | 写 | 一键开 `count` 个礼盒，合并同类奖励行 |
| `cs_box_shopboxdtl` 0x2EF4 → `sc_box_shopboxdtl` 0x2EF5 | 查询 | 三张宝箱卡各三档奖池的刷新时间（9 × u32） |
| `cs_box_shop_view` 0x2EF6 → `sc_box_shop_view` 0x2EF7 | 查询 | 旧版面板当前待领取 offer 行（status + rows） |
| `cs_box_shop_refresh` 0x2EF8 → `sc_box_shop_refresh` 0x2EF9 | 写 | 推进该层/模式 offer 计数并返回新 offer + 刷新时间 |
| `cs_box_shop_get` 0x2EFA → `sc_box_shop_get` 0x2EFB | 写 | 按当前 offer 扣费发奖（物品/钻石单抽或十连） |
| `cs_box_free_get` 0x2EFC → `sc_box_free_get` 0x2EFD | 写 | 旧版每日免费领奖（用钻石免费计数，发当前 offer） |

旧版 `TK_ShopBoxTemplete` 四条已由协议级 handler 实现，但原
`PM_LayerCardBoxShop` 面板是死 UI（§7.2），无法从当前客户端原 UI 到达；不删节点、
不做 Frida 伪造。原版精确概率表：客户端资源里没有可直接读的概率列，见 §4.3「权重」。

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

### 2.6 开箱回包（`sc_box_item @0x1f67678` / `sc_box_item_multi @0x1f67b9c` 同形）

```
u8  status            1 = 成功；2 = 拒绝（非法/非礼盒/库存不足）
-- 仅 status == 1 时继续 --
u16 n                 奖励行数（同开多箱时同类合并）
n × { u8 wire_type, u32 value }
u16 itemId            本次消耗的礼盒 id；客户端据此自己 removeItemByTypeID
```

`status == 2` 只回 1 字节，不读后续字段。`wire_type` 与 §2.4 同语义：
`1` = 金币（`value` 直接是金币数，底层记 `kGoldItemId=20007`）、
`6` = 道具（`value = (itemId << 16) | count`）、
`7` = 精灵（`value = (gerTypeId << 16) | count`，`ApplyBoxRewards` 生成 `count` 只）。

请求体：`cs_box_item` = `u16 itemId`；`cs_box_item_multi` = `u16 itemId, u32 count`
（`count` 允 1..100）。非 Type 24、未知礼盒、`count == 0`、超上限或库存不足均只回
status 2；合法开箱先扣礼盒再发奖，`SaveRole` 落库后才写回包。

### 2.7 `sc_box_shopboxdtl` @0x12f48dc

```
9 × u32   // 外层 3 张卡，内层 3 档（mode 0/1/2）的刷新时间戳
```

客户端逐项调 `PM_CallShopTemple::setShopRefreshTime(value, mode)`，写入模板对象
`+0x44/+0x48/+0x4c`；`PM_NodeCardBoxItem::onResh/timeTime` 把它与
`SocketClient::getServerTime` 比较决定是否刷新。服务端九项统一发
`LocalDayEnd(now)`（下一个本地零点 Unix 秒），与每日 24 点刷新语义一致。
`cs_box_shopboxdtl` 为空包，登录时 `PM_CallShopInterface::onLoadingScene` 自动发。

### 2.8 旧版扭蛋 4 条（0x2EF6 / 0x2EF8 / 0x2EFA / 0x2EFC）

* `cs_box_shop_view 0x2EF6 {u32 boxId, u8 mode} -> 0x2EF7`：
  `u8 status`；`status == 1` 时继续 `u16 count + count × {u8 type, u32 value}`。
* `cs_box_shop_refresh 0x2EF8 {u32 boxId, u8 mode} -> 0x2EF9`：
  `u8 status`；`status == 1` 时 `u16 count + count × row + u32 refreshTime`
  （`LocalDayEnd(now)`，下一个本地零点）。
* `cs_box_shop_get 0x2EFA {u32 boxId, u8 mode} -> 0x2EFB`：只有 `u8 status`。
* `cs_box_free_get 0x2EFC {u8 freeId} -> 0x2EFD`：只有 `u8 status`。
* 行格式同 §2.4（type 6 道具 `itemId<<16 | count`，type 7 精灵
  `gerTypeId<<16 | count`，服务端只发 6/7）。
* 状态码：1 成功；2 免费次数已用完（`sc_box_free_get` 特判）；3 非法
  box/mode/freeId 或货币/钻石不足（客户端按错误提示处理）。
* `ResponseCommandFor` 显式列出 4 条 +1 映射（0x2EF6→0x2EF7、0x2EF8→0x2EF9、
  0x2EFA→0x2EFB、0x2EFC→0x2EFD），`--self-test` 4 条断言锁死。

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
`kDailySpendDiamond`（`role_daily` key **2**，对应任务日常条件 `145`）并
`PushTaskChange`。所有状态推送（`PushItems/PushItemCounts/PushCurrency/PushTaskChange/
PushGersNew`）都在回包前以 pre-push 入队，保证回包触发面板重绘时客户端内存已更新；
道具栈耗空改发 `0x297b sc_item_delete_notify`（`0x2976` 会留零计数幽灵行），
`SaveItems` 会删除归零行避免重启复活；抽到的新精灵发 `0x28ea sc_ger_new_list`
（`{u16 count, count × (u64 uid + 31 字段 GerData)}`），背包当场上数并标「新」。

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
* 抽到的精灵直接 push 进 `role->gers`，装备/货币走 `GrantRewards`，再按
  `PushItemCounts` / `PushItems` / `PushGersNew` / `PushCurrency` / `PushTaskChange`
  顺序 pre-push；`SaveRole` 在回包前落库并给新精灵分配 uid。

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

### 4.4 礼盒开箱模型（切片 2，自建确定性奖池）

`xml/item` 的 Type 24 有 459 行，但只有 `Name/Star`、没有概率或奖励列；客户端
`sc_box_item` 只消费回包，因此服务端按礼盒 id 家族映射到同星奖池（可换模型不影响协议）：

| 礼盒 id | 奖励 |
|---|---|
| 21510 | 金币 × 1000（`wire_type=1`） |
| 11..17 | 同星 `Type 50..55` 装备（空则放宽任意星），`wire_type=6` |
| 21..26 | 同星非 `is_light` 精灵，`wire_type=7` |
| 70..76 | 同星 `Type 94/95`（钥石/纯晶） |
| 134..137 | 同星 `Type 95` |
| 158..161 | 同星 `Type 94` |
| 其他 Type 24 | 金币 × `100 * max(star, 1)`（五星普通礼盒 = 500 金币） |

* **随机种子**：`role.id * 0x9e3779b97f4a7c15 ^ (today << 32) ^ (item_id << 8) ^
  开箱前库存`，用 `std::mt19937_64`；同角色同本地日同库存可复现。
* **多开合并**：`AppendBoxReward` 把 `wire_type/type_id/spirit/star` 相同的奖励行相加，
  `wire_type >= 6` 时 `count` 打包上限 `0xFFFF`；精灵行在 `ApplyBoxRewards` 按总
  `count` 逐只生成 `Ger`，金币行 `value` 为总金币。`kBoxItemOpenMax = 100`。
* **推送顺序**：开箱回包前按 `PushItems`（奖励装备/道具）、`PushGersNew`（新精灵
  `0x28ea`）、`PushCurrency`（若产金币等货币）做 pre-push，客户端收到回包即见新库存。
* **不推礼盒删除**：`sc_box_item` / `sc_box_item_multi` 自己用尾部 `u16 itemId` 调
  `ItemManager::removeItemByTypeID`；服务端不再推 `0x297b/0x2976`，否则会二次删除。

### 4.5 概率公示面板（B6，2026-12-19，只读）

客户端 `PM_RateManager` 的三条命令原来落到生成桩（空类别/空分组），现由
`World::OnRateInfo/OnRateClass/OnRateSearch` 按本服自建模型真实应答，不落库、不改 schema：

* `cs_rate_info 0x5B69 → sc_rate_info 0x5B6B`：`u16 count` + `{u8 classId, string name}`；
  当前 4 类 `1 扭蛋概率 / 2 装备礼盒 / 3 精灵蛋 / 4 其他礼盒`。
* `cs_rate_class 0x5B6C → sc_rate_class 0x5B6F`：请求 `u8 classId`；回复
  `u8 classId` + `u16 groupCount` + 每组 `{u32 groupId, string name, u16 itemCount, item...}`，
  行 `{u32 itemId, string itemName, u16 probability, u32 count, u8 type}`；
  `probability` 是万分比（`10000=100%`，客户端按 `prob*0.01` 显示 `%g%%`），
  `type==1` 为道具、否则为精灵；`groupId` 非 0 时客户端按 `xml/item` 模板名显示标题，
  行 `itemId` 非 0 时同理按模板取名字，0 则直接用字符串名。
* `cs_rate_search 0x5B70 → sc_rate_search 0x5B71`：请求 `{u16 count, u32 ids[], string keyword}`；
  回复先原样回显 count/ids/keyword，再发 `u16 groupCount + groups`；客户端把结果装进
  `classId 0`「搜索结果」并重建类别列表。服务端对组名/行名做大小写不敏感子串匹配，
  也支持请求 ids 命中组/行的模板 id。
* 数据来源与自建模型完全一致：
  * 扭蛋 6 组按 `BoxStarForDraw` 星级权重换算万分比（精灵物品抽 3/4/5★ =
    `7000/2500/500`，精灵钻石抽 4/5★ = `7500/2500`，装备物品抽 = `2500/3500/2500/1000/500`，
    装备钻石抽 = `3000/4000/2000/1000`，训练师物品抽 = `3500/3500/2000/1000`，
    训练师钻石抽 = `3500/3500/3000`）。
  * 装备礼盒 11..17 = 同星 Type 50..55 池；训练师礼盒 70..76 = Type 94/95（无同星行时
    按服务端模型放宽到全池）；Z 纯晶 134..137 = Type 95；钥石 158..161 = Type 94；
    组内按池大小均分 `10000`（余数补给前几行，和严格 10000）。
  * 精灵蛋 21..26：池最多 729 只，避免建立巨大列表节点，每组 1 行 `100%` 标
    `N星精灵（N种等概率）`（N 为真实非闪光同星池数量）。
  * 金币箱 21510：`金币*1000 100%`。
* 响应命令映射：`ResponseCommandFor` 补 `0x5B69→0x5B6B`（+2）与 `0x5B6C→0x5B6F`（+3），
  `0x5B70→0x5B71` 仍是 +1。
* 真机验收（arm64 原 UI）：主城快速入口翻页 `(1012,1938)` → `概率查询 (890,1938)` →
  `PM_LayerRateMain`「道具概率查询」显示 4 类与万分比组；搜索 `1` 经原 `CCEditBox`
  （IME 勾 `(1004,2141)` 提交）→ `0x5b70 ids=6 keyword=1` → `0x5b71 404B` →
  「搜索结果」4 组 21 行；截图 `artifacts/b6_*_20261219.png`。

## 5. 验收

* B6 概率公示（2026-12-19）：`--self-test` 三条响应命令映射断言；`vertical_slice`
  新增 B6 4 条断言 → **308 条 ×2**（两个 fresh DB）全绿；`persistence_check` **207 条**
  全绿（无 schema 改动，仍 v40）。
* 切片 2 基线（历史）：`vertical_slice` **293 条 ×2**；`persistence_check` **194 条**。
* `vertical_slice` 第 32 节共 19 条断言（切片 1 的 13 条 + 切片 2 追加 6 条：
  `sc_box_shopboxdtl` 9 个日刷新时间戳、拒绝用例（非礼盒/未知 id/count=0 → status 2
  且无尾随 id）、`cs_box_item` 金币箱 +1000 币并写 0x277D 推送、库存 6→5 且无
  礼盒 item 推送/删除、`cs_box_item_multi` 5 箱聚合为单行 5000、1 星装备箱两件
  Type 50..55 1★ + 推送、7 星精灵蛋两只非闪光 7★ 精灵 + `sc_ger_new_list`）：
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
  * 邮件发放 20039 后付费训练师装备物品抽扣 1 个能量陀螺、奖励装备入包并跨 SIGKILL；
  * 二次付费抽把货币栈从 1 耗到 0 后，`bag` 该栈为 0、重启后仍为 0（旧行不复活）。
* `persistence_check` phase 48（切片 2 追加 2 条）：
  * 金币箱（3 个）单开 + 多开 2 个合计 +3000 金币、装备箱 1 件 1★ Type 50..55、
    精灵蛋 2 只 7★ 非闪光精灵均入包/入列，三箱库存清零，同时 9 项 `0x2EF5` 等于
    下一个本地零点；
  * SIGKILL 重启后三礼盒保持 0，金币、装备与精灵数保持，验证开箱落库。
* 协议级实测记录见 `NEXT_STEP.md` 2026-12-17 扭蛋/宝箱商店条目。
* 切片 3（legacy 4 条，2026-12-20）：`--self-test` 4 条映射断言；`vertical_slice`
  第 32 节新增 6 条 → **323 条 ×2**；`persistence_check` phase 54 新增 2 条 →
  **213 条**，`SCHEMA_VERSION=44` 不变（详见 §7）。

## 6. 遗留

1. **真机 A1 已完成（2026-12-17）**：主城 `(428,970)` 打开原 `PM_LayerNewEgg` →
   三卡 24001/24002/24100、400/4000、免费次数展示 → 精灵球单抽/十连、物品与钻石
   免费、卡2/3 免费与付费、结果弹窗与顶栏/背包即时刷新全部真机通过；服务端重启 +
   客户端冷启动后免费计数与抽到的精灵/装备保留。证据：
   `artifacts/egg_panel_20261217.png`（三卡面板）、`egg_single_card_20261217.png`
   （单抽「恭喜主人获得」）、`egg_item_ten_popup_20261217.png`（十连弹窗）、
   `egg_item_drained_20261217.png`（精灵球 11→10→0 后顶栏/背包）、
   `egg_diamond_ten_popup_20261217.png`（钻石十连）、
   `egg_final_restart_tab{0,1,2}_20261217.png`（重启后三 tab 免费计数保持）、
   `bag_after_delete_notify_20261217.png`（0x297b 清空后无幽灵行）、
   `bag_spirits_after_restart_20261217.png`（重启后精灵保留）、
   `bag_spirits_after_pull_20261217.png`（0x28ea 推送后背包 51→52 带「新」）、
   `bag_trainer_equip_20261217.png`（抽到的装备可见）。
   服务端日志关键行：`box shop role=1 box=24001 mode=0 draws=1 ... reward_type0=7`、
   `box free role=1 id=...`、`[net] session 1 pre-push cmd=0x297b out=10B`、
   `[net] session 1 pre-push cmd=0x28ea out=88B`；DB 终态见 `NEXT_STEP.md` 2026-12-17
   A1 条目。本轮修掉的三个状态同步缺陷见 §4.1。
2. **旧版同族命令（已完成，2026-12-20）**：`cs_box_shop_view 0x2EF6`、
   `cs_box_shop_refresh 0x2EF8`、`cs_box_shop_get 0x2EFA`、`cs_box_free_get 0x2EFC`
   已按协议级 handler 实现并持久化断言；原 `PM_LayerCardBoxShop` 面板是死 UI（§7.2），
   因此没有也不算 arm64 原 UI 验收。切片 2 的 `0x2EE1/0x2EED/0x2EF4` 已在 B1 真机验收。
3. **原版概率**：已复查客户端全部 1033 张表与 APK 资产，无扭蛋概率表；客户端的
   概率公示面板（`PM_RateManager`：`0x5B69/0x5B6C/0x5B70`）也是从服务端收
   `u16 probability` 万分比，故没有官方服/历史抓包/服务端配置时无法还原精确值。
   未来拿到旧配置再替换 `BoxStarForDraw` 权重即可，协议不变。
4. **入口**：主城扭蛋入口与 `PM_LayerNewEgg` 原面板闭环均已真机确认。
5. **切片 2 真机验收已完成（2026-12-18，arm64 AVD 原面板/原按钮）**：
   * 登录即发 `cs_box_shopboxdtl`：日志 `cmd=0x2ef4 in=0B -> out=36B`；只读探针
     `tools/frida_shopdtl_state.py` 读客户端 `PM_CallShopInterface` 三张卡的
     `PM_CallShopTemple` 为 3×3 个 `1797609600`（下一个本地零点），证明原解析器消费成功。
   * 底栏 `背包(282,2119)` → 礼盒页（`artifacts/b1_bag_box_20261218.png`）：
     现有 63 五星符文盒×2、81 五星一转礼盒×2、84 五星二转礼盒×2。
   * 点单开 `(885,1790)` 开 84：`[world] box open ... box=84 count=1 left=1 rows=1
     reward_type0=1 reward0=20007 coin=53175974`、`cmd=0x2ee1 in=2B -> out=10B`、
     pre-push `0x277d/0x277f/0x27c3`；弹窗金币 ×500，库存 2→1
     （`artifacts/b1_box_single_popup_20261218.png`）。
   * 关闭弹窗后点 `(885,1905)` 开 81×2：`[world] box open ... box=81 count=2 left=0
     rows=1 reward_type0=1 reward0=20007 coin=53176974`、`cmd=0x2eed in=6B -> out=10B`、
     同样三项 pre-push；弹窗一行金币 ×1.00千，库存 2→0
     （`artifacts/b1_box_multi_popup_20261218.png`）。
   * 回归原扭蛋面板：主城 `(428,970)` 打开 `PM_LayerNewEgg`，登录后客户端已发
     `cmd=0x2ee7 in=0B -> out=59B`、`cmd=0x2eef in=0B -> out=8B`，面板正常显示
     （`artifacts/b1_egg_panel_20261218.png`）。全程无 SIGSEGV。
   * DB 终态：`role.gold 53175474 -> 53176974`（+1500 = 500+2×500），`item 84` 2→1、
     `81` 2→0，`63` 仍为 2；验收前备份 `/tmp/pkq_b1_before.db`。服务端日志 `/tmp/pkq_srv.log`。


## 7. 旧版扭蛋 4 条（M27 legacy，2026-12-20）

### 7.1 命令与回包

| 请求 | 请求体 | 回包 | 回包体 |
|---|---|---|---|
| `cs_box_shop_view` 0x2EF6 | `u32 boxId, u8 mode` | `sc_box_shop_view` 0x2EF7 | `u8 status`；1 时 `u16 count + count × {u8 type, u32 value}` |
| `cs_box_shop_refresh` 0x2EF8 | `u32 boxId, u8 mode` | `sc_box_shop_refresh` 0x2EF9 | `u8 status`；1 时 `u16 count + count × row + u32 refreshTime` |
| `cs_box_shop_get` 0x2EFA | `u32 boxId, u8 mode` | `sc_box_shop_get` 0x2EFB | 仅 `u8 status` |
| `cs_box_free_get` 0x2EFC | `u8 freeId` | `sc_box_free_get` 0x2EFD | 仅 `u8 status` |

行格式与 §2.4 一致（type 6/7 packed），`refreshTime = LocalDayEnd(now)`。
状态：1 成功 / 2 免费次数用完 / 3 非法或资源不足。

### 7.2 可达性：原 UI 死代码（不删节点、不做 Frida 伪造）

* `PM_LayerCardBoxShop::create` raw addr `0x13e1a78` 无 BL/B 调用、无 ADRP+ADD
  引用，数据区仅 `.text` 内 unwind 信息一处命中；其构造 C1 也只被 `create` 调用。
  `PM_LayerCallShopNewMain::create`（`0x13c65b0`）同样无调用者。
* 当前客户端主城「扭蛋」入口走
  `PM_CallShopInterface::createFunctionDialog -> PM_LayerNewEgg::create`
  （tail `b 0x172a994`，`gui_main_gashapon.ccbi`），使用的是已实现的
  `0x2EE3/0x2EE7/0x2EEB/0x2EEF/0x2EF1/0x2EE1/0x2EED/0x2EF4` 链。
* 反编译依据：`reverse/code/readable/PM_CallShopInterface/*`、
  `PM_LayerCardBoxShop/{init,onServerMsgRecv,timeTick}.c`、
  `PM_NodeCardBoxItem/*`、`PM_LayerCardBoxShow/*`、`global/FUN_012f3a14.c`、
  `global/FUN_012f3e90.c`。
* 结论：旧 4 条无法从活客户端原面板点击到达，按协议级 + 持久化断言覆盖，
  不伪造回包充作真机验收。

### 7.3 服务端自建模型（复用 M27 helper，无 schema 变更）

* 层/箱：`BoxLayerOf` 接受 24001/24002/24003/24100（24003 归一为 24100）。
* 模式：`mode 0` 物品单抽（1 draw，扣 1 个该层货币道具，非 premium）；
  `mode 1` 钻石单抽（1 draw，扣 `cost1=400`，premium）；
  `mode 2` 钻石十连（10 draws，扣 `cost10=4000`，premium）；
  `mode 3/4` 物品十连（10 draws，扣 10 个货币道具，非 premium）；其它 mode 回 status 3。
* offer 计数键：`role_daily.key = 17 + layer*3 + slot`（keys 17..25，复用现有表，
  **无 schema 变更，仍 v44**）；slot 0 = 物品抽（mode 0/3/4 归一化，因旧客户端把
  3/4 回包按数组 0 存），slot 1 = 钻石单抽，slot 2 = 钻石十连。
* 确定性预生成：`seed = role.id * 0x9e3779b97f4a7c15 ^ (today << 32) ^
  (canonicalId << 8) ^ (slot << 4) ^ (counter * 0x9e3779b97f4a7c15)`，
  `std::mt19937_64` 循环 `draws` 次 `MakeBoxReward`，故 view/refresh 返回的行与
  get/free_get 实际发放完全一致。
* `view`：只读当前 counter，返回 status 1 + rows；非法回 status 3（1 字节）。
* `refresh`：该 slot counter +1 并 `SaveRole`，用新 counter 生成 rows，回
  status 1 + rows + `refreshTime=LocalDayEnd(now)`；非法回 status 3。
* `get`：校验后按当前 counter 生成 offer；物品模式 `ConsumeItem` 扣 1/10 个货币道具，
  钻石模式检查并扣 `cost1/cost10` 且 `AddDailyCounter(kDailySpendDiamond)`；
  资源不足/非法回 status 3 且不改状态；`ApplyBoxRewards` 发奖、slot counter +1、
  一次 `SaveRole`、回 u8 1；pre-push 顺序同 `OnBoxShop`（物品 `PushItemCounts`；
  钻石 `PushCurrency` + `PushTaskChange(kTaskConditionSpendDiamond)`；
  `PushItems/PushGersNew` 均 `pre_push=true`）。
* `free_get`：`freeId 1/11 -> layer 0`、`2/12 -> layer 1`、`100/110 -> layer 2`
  兼容别名；用现有钻石免费计数 `BoxFreeKey(layer, true)`（keys 9/11/13）与
  `BoxFreeMax(true)=1` 判断，已用回 status 2；否则按 layer/mode=1 当前 slot1
  counter 生成 offer 发奖，slot counter +1 且 free key +1，`SaveRole`，回 u8 1，
  pre-push items/gers（有货币则 `PushCurrency`）。
* 日志：`[world] box legacy view/refresh/get/free ...` 便于断言与排障。

### 7.4 断言

* `frame.hpp` + `main.cpp --self-test`：4 条显式 `ResponseCommandFor` + 4 条断言。
* `tools/vertical_slice.py` 第 32 节新增 6 条：view/refresh 生成 3-5★ 精灵且
  `view1 == refresh`、`refreshTime≈LocalDayEnd`；非法 box/mode/freeId → 3 且仅 1B；
  物品单抽扣 1 精灵球且 ger 推送 == view preview；钻石单抽扣 400 且装备入包/推送
  == view preview；未持有 20039 时 get(24100,0)=3 不改状态；free_get(1)=2、
  free_get(2) 发放 preview 装备且 `box_free_info[3]` +1、二次=2。
  总 **323 PASS ×2**（两个 fresh DB）。
* `tools/persistence_check.py` phase 54（新增 2 条）：view0→refresh1→view1==refresh1
  →get(24001,0)=1 按 preview 发奖→view2；free_get(2) 发 preview 装备且二次=2；
  sqlite 查 `role_daily` keys 17/21/11 = 2/1/1；SIGKILL 重启后 view2/背包/ger 保持、
  再次 free_get(2)=2、`PRAGMA user_version=44`。总 **213 PASS**。
* 无 arm64 原 UI 验收：原因见 §7.2（原面板死代码不可达），不伪造。


## 8. 传奇扭蛋 / 点券商城（function type 802 `PM_TicketInterface`，2026-12-20）

### 8.1 命令与回包

| 请求 | 请求体 | 回包 | 回包体 |
|---|---|---|---|
| `cs_box_ticket_info` 0x2F00 | 空 | `sc_box_ticket_info` 0x2F01 | `u16 costOne, u16 costTen`（280 / 2800） |
| `cs_box_ticket_shop` 0x2EFE | `u8 mode` | `sc_box_ticket_shop` 0x2EFF | `u8 status`；status 1 时 `u16 count + count×{u8 type=7, u32 (type_id<<16 \| 1)}`，拒绝只回 `u8 2` |

另推 `sc_role_update_ticket` 0x27B3 `{u32 ticket}`，在成功回包前 `pre_push`，让
`TK_RoleData +0x19c` 与 `PM_LayerTicketMain::onResetWnd` 的点券余额即时刷新。
`protocol.yaml` 原先按 `int` 记录 0x2EFE 的请求参数；反编译
`PM_TicketInterface::cs_box_ticket_shop @0x1d08690` 实际用 `WriteUINT8`，故请求体按
1 字节解析（yaml 同步为 `['unsigned char']`）。

### 8.2 反编译依据与可达性

* `cs_box_ticket_info` 发送为空体；`sc_box_ticket_info @0x1d08cac` 把两个 `u16`
  存到 `+0x30/+0x32`，`PM_LayerTicketMain::onResetWnd` 用 “X %d” 打印。
* `sc_box_ticket_shop @0x1d08760` 的行类型 1..5 是固定货币（20007/20008/6/5/4），
  6 是背包道具，7 是精灵（打包 `type_id<<16 | count`）；本切片只发 type 7 且每抽 1 只。
* `TH_RoleData/TK_RoleData::sc_role_update_ticket @0x1f3b938` 写 `+0x19c`；
  `TK_RoleData/sc_role_update_ticket.c` 注册在 `TK_RoleData` 构造、两个析构里反注册。
* `PM_TicketInterface::getFunctionType()` 返回 `0x322`；`xml/functions` 中 802
  传奇扭蛋 1 级。`PM_NodeNewEgg` / `PM_LayerTicketMain` 有正常 create 链，客户端加载
  时会发 `cs_box_ticket_info`。**本轮未跑 arm64 原 UI 验收**，只做协议级 + 持久化断言，
  不伪造回包充作真机结论。

### 8.3 服务端模型（schema v46）

* shipped client 没有点券扭蛋的价格/奖励表，只有 banner 精灵清单
  `xml/item/showGer`；catalog 解析其中 57 行 `<Ger>` 的去重 `gertypeid`（33 个：
  7010..7360 中实际存在者，均在 `xml/general`），日志
  `[catalog] 33 ticket-shop spirits (xml/item/showGer)`。
* 价格与奖池是**服务端自建模型**：单抽 280 点券、十连 2800 点券；奖池对 33 个
  `showGer` 精灵等概率均匀抽取，每抽生成一只 `Ger`（星级取 `xml/general` 的
  `star`，缺失/0 时退 1）。点券余额为新列 `role.ticket`（v45→v46，旧角色默认 0），
  登出/重启保持；不实现充值/退款，点券获取留给活动/运营。
* 模式：`mode 1` 单抽、`mode 2` 十连（各回 1 / 10 行）；其它 mode 或余额不足/
  奖池为空/无权角色一律只回 `u8 2`，不改库、不推送。
* 抽卡确定性：`seed = role.id*0x9e3779b97f4a7c15 ^ (LocalDay<<32) ^
  (before*0x9e3779b97f4a7c15) ^ mode`，用 `std::mt19937_64` 从池中均匀取；
  扣除点券、追加精灵后 `SaveRole`，再 `pre_push` 0x27B3（剩余点券）与 0x28EA
  （`sc_ger_new` 新精灵），最后回 status/count/rows。日志
  `[world] box ticket shop role=... mode=... draws=... ticket=...->... first=...`。
* `sc_role_info` 字段 53 改由 `WriteU32(role.ticket)` 回填（原先恒 0）。

### 8.4 断言

* `frame.hpp` `ResponseCommandFor` 显式补 `0x2F00→0x2F01`、`0x2EFE→0x2EFF`；
  `main.cpp --self-test` 新增 2 条映射断言。
* `tools/vertical_slice.py` M27 slice 8 步骤：核对 0x2F00 回 280/2800；余额 0 时
  0x2EFE 拒绝为 `(2, [])`；非法 mode 同样回 `(2, [])` 且只回 1 字节；被拒后
  快照不变、无 `0x27B3`/`0x28EA` 推送。总 **331 PASS**。
* `tools/persistence_check.py` phase 56（schema v46）：DB 置点券 3080 → 0x2F00 回
  280/2800 → 非法 mode 被拒 → 单抽回 `(1, [(7, 7070, 1)])`、点券 3080→2800 并收
  0x27B3 推送 → 十连回 10 行（type 7、`type_id` 在 `showGer` 池内）、余额→0、
  pre-push `0x28EA` → DB `role.ticket=0`、`ger` 增 11 且最近 11 只顺序与回包一致；
  SIGKILL 重启后余额 0、价格仍 280/2800、空钱包再抽被拒且无推送；v36/v37/v38
  旧库迁移路径补 `DROP COLUMN ticket` 并断言 v38→v46 重加该列默认 0。总
  **220 PASS**，`SCHEMA_VERSION=46`。
