# M51 背包与精灵出售（`cs_item_sell 0x296F` / `cs_ger_sell 0x28AE`）

出售是两条独立协议，不是同一条协议按类型混发：`PM_LayerSale::onSaleClicked`
@`0x018d1224` 先清空 `ItemManager` / `TK_GerManager` 的出售标记，再遍历已勾选集合
分别设置 `ItemData::setReadyForSell` 与 `GerData::setReadyForSold`，最后若各自有选中项
就分别调用 `ItemManager::cs_item_sell` 和 `TK_GerManager::cs_ger_sell`。两条协议共用
`xml/description/item_sell_result` 的三个状态码：`1` 成功、`2` 背包/仓库中无此对象、
`3` 不可出售。

## 1. 线格式

### 1.1 `cs_item_sell 0x296F` → `sc_item_sell 0x2970`

请求（`ItemManager/cs_item_sell.c` @`0x01d943cc`）：

```
u8 0
u16 0x296F
u16 count
count × u64 itemUID
```

服务端 MVP 的 `itemUID` 就是 item id（`WriteItemBag` 以 item id 作 uid）。

成功回包（`PM_LayerSale::sc_item_sell` @`0x018d51e0` + `FUN_018d508c`）：

```
u8 1
u16 n
n × { u8 kind, u16 id, u32 count }
u32 totalGold
```

失败回包只有 `u8 status`（2 或 3），客户端用它显示 `item_sell_result` 的对应文案。
`kind` 为 `1` 表示道具；每个被选中的道具整堆出售，`id` 为 item id，`count` 为整堆
数量，`totalGold` 是该次出售获得的金币总数。`sc_item_sell` 成功后客户端自己通过
`ItemManager::removeItemAfterSell` @`0x01dadb14` 按 `getReadyForSell` 标记移除本地
已售堆，因此服务端不需要再推 `0x297B` 删除帧。

### 1.2 `cs_ger_sell 0x28AE` → `sc_ger_sell 0x28AF`

请求（`TK_GerManager/cs_ger_sell.c` @`0x01fa1a54`）：与道具请求同形，
为 `u16 count` + `count × u64 gerUID`（这里的 uid 是角色拥有的精灵实例 id）。

成功回包（`PM_LayerSale::sc_ger_sell` @`0x018d6818` + `FUN_018d6440`）：

```
u8 1
u16 n
n × { u8 kind=2, u16 typeID, u32 count }
```

精灵回包没有末尾的 `totalGold`；`FUN_018d6440` 用每行 `kind/typeID/count` 构造
“出售成功”的 `TK_MessageTitleWithDetail` 列表。服务端把同一 `typeID` 的多个实例
合并成一行并填数量。`TK_GerManager::sc_ger_sell` 只读状态并清出售标记，不删除本地
精灵；因此服务端在成功时对每个被售 uid 推一条 `0x28BE sc_ger_del`
（`PushGerRemoved`），客户端据此从精灵列表移除。

## 2. 可售集合与价格

- **道具**：`xml/saleitem` 是单列 TSV（表头 `saleitem` / `物品id` / `INT`），
  v9.7.1 只有 `33107 赛球`、`33108 奖杯` 两行。`Catalog::IsSaleItem` 按该白名单判定；
  单价取 `xml/item/item` 的 `Cost`（两者均为 100），整堆总价为
  `Cost × stack.count`。`ItemProto` 新增 `cost` 字段，由 `Cost` 属性解析。
- **精灵**：`TK_GerManager::getSalePrice` @`0x01fa3954` 只接受 `typeID ∈ 2..9`，
  映射到 `xml/shop/goods` 的 `12001..12008` 并返回该 goods 的 `Price`；本 build
  八行全部为 `MoneyType="2" Price="500"`。其余 type（例如 starter `5020`、`2010`）
  返回 0，按不可出售处理。`Catalog::GerSalePrice(type_id)` 直接实现同一映射，
  不另写价格常量。
- 货币是 **金币**（`role.gold`，`Role::gold` u64 存储 / `sc_role_update_coin 0x277D`
  首个 u64）。成功出售沿 `PushCurrency` 统一推送 `0x277D` / `0x277F` / `0x27C3`。

## 3. 服务端实现

- `Catalog`（`include/pkq/catalog.hpp`、`src/catalog.cpp`）：新增 `ItemProto::cost`、
  `sale_item_ids_`、`IsSaleItem` / `sale_item_count` / `GerSalePrice`，加载
  `xml/saleitem` 与 `xml/item/item` 的 `Cost`。
- `World::OnItemSell`（`src/world.cpp`）与 `World::OnGerSell`：
  先完整校验所有 uid（空列表、零值、重复、越界、缺失 → 状态 `2`；不在白名单 /
  无有效价格 → 状态 `3`），全通过后才扣道具/删精灵并加金币，任何失败都不产生
  部分修改。请求条数上限 `kSellMaxUids = 1000` 作为内存/解析保护。
- 金币入账前做 `int64` 溢出检查；`OnItemSell` 还把出售明细行写入成功回包，
  `OnGerSell` 按 typeID 聚合并推 `0x28BE`。精灵出售同时清掉阵型/幻影队伍中对该
  实例的引用，并移除挂在该实例上的装备记录，保证角色状态自洽。
- 先 `repository_->SaveRole(*role)` 落库，再推货币/删除帧并写回包；没有新表或新列，
  schema 仍为 v60。

## 4. 验证

- `--self-test`：fixture 增加 `saleitem`、带 `Cost` 的 `item/item`、`goods` 12001..12008，
  断言白名单、`Cost` 解析、`GerSalePrice(2/9)=500` 与非法 type 为 0。
- `vertical_slice.py`：新增 M51 三条断言（共 **445 PASS**）——非法 uid 状态码；
  `33107 x3 + 33108 x2` 整堆出售得 500 金币、成功回包行与总额；types `2 x2 + 9`
  出售得 1500 金币、回包按类型合并、0x28BE 删除帧、金币与 0x277D 推送一致。
- `persistence_check.py`：phase 86 两条（共 **317 PASS**）——直接种库后出售道具/精灵，
  检查回包、推送、金币与 SQLite `role/item/ger` 行；SIGKILL 重启后金币、背包与精灵
  列表完整保留。
- `stub_report.py --no-log`：`298 implemented / 958 stubs`
  （`0x296F`、`0x28AE` 从桩转为真实 handler）。
- 原 UI 真机面板验收未在本切片执行；协议与持久化证据如上，UI 侧仅按反编译线格式对齐。

## 5. 相关反编译入口

- `reverse/code/readable/ItemManager/{cs_item_sell,sc_item_sell,removeItemAfterSell,clearItemForSell}.c`
- `reverse/code/readable/TK_GerManager/{cs_ger_sell,sc_ger_sell,clearGerForSell,removeGerAfterSell,getSalePrice}.c`
- `reverse/code/readable/PM_LayerSale/{onSaleClicked,onServerMsgRecv,sc_item_sell,sc_ger_sell}.c`
- `reverse/code/readable/global/FUN_018d508c.c`、`FUN_018d6440.c`
- 配表：`xml/saleitem`、`xml/item/item`（`Cost`）、`xml/shop/goods`（12001..12008）、
  `xml/description/item_sell_result`、`xml/description/gameinfo` Type 25
