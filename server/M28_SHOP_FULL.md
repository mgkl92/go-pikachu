# M28 109 商店补齐（TK_ShopManager / PM_ChargeInterface，schema v48）

> 状态：2026-12-20 协议级 + 持久化断言全绿。`TK_ShopManager` 剩余 STUB
> 8 条命令全部换成真实 handler；本轮未跑 arm64 原 UI 验收（按 B7 规则，
> 原入口可达但本次只做协议/持久化断言，不做 Frida 伪造）。

## 1. 命令与线形

协议形状以 `server/protocol.yaml` 与反编译 readable 为准：

| 命令 | 请求 | 应答 | 说明 |
|---|---|---|---|
| `cs_shop_encounter 0x29D6` | 空 | `0x29D7`：`u16 count`；每行 `u16 shopId, u32 refreshSec, u16 goodsCount, goodsCount×u16 goodsId`；末尾 `u32 unionRefreshCost` | `sc_shop_encounter` 读 50000 时转 `TK_MysterShopInfo`，末尾 u32 是 `PM_UnionShop::onFreshClick` 的 `getUnionCoinRefresh` 门槛 |
| `cs_shop_refresh 0x29E0` | `u16 shopId` | `0x29E1`：`u8 status`；1 时 `u16 count(=1) + 上表同一行` | 6666 扣 50 钻石；50000 扣 50 公会货币；成功后刷新时间为 `now + 6h` |
| `cs_shop_seed 0x29E7` | 空 | `0x29E8`：`u16 count`；每行 `u16 seedType, u32 price, u32 goodsId, u32 harvest` | 固定读 `getShopInfoByID(0x1a14)` = 6676 种子商店的 5 行；`seedType` 来自 `xml/homeland`，harvest 取奖励数量 |
| `cs_shop_set_pay_type 0x29EC` | `u32 payType, u32 channel, u16 n, n×u32` | `0x29ED` 空体 | 协议无 response_fields |
| `cs_shop_family_limit_info 0x29E2` | 空 | `0x29E3`：`u8 status=1, u16 count`；每行 `PM_UnionShopInfo::read`：`u8 shopId, u8 levelLimit, u16 buyTimesLimit, u16 useTimes, u16 costUnionCoin, TK_RewardData` | 4 档固定公会限购行；`TK_RewardData` = `WriteRewardInfo` 形状（5×u32 + item 行 7B + ger 行 6B） |
| `cs_shop_family_lilmit_buy 0x29E4` | `signed char/ u8 shopId` | `0x29E5`：`u8 status` | 1 成功；2 次数用尽；3 公会货币不足；6 无该行 |
| `cs_role_newLimit_all 0x2657` | 空 | `0x2658`：`u16 count` | 每活动点击限制未建模，回空列表 |
| `cs_activity_get_payExt_info 0x2EBC` | 空 | **`0x2793`**：`u32 payInfoId` | 客户端预期号不是 +1；`ResponseCommandFor` 显式 `0x2EBC -> 0x2793`，`TK_RoleData::onServerMsgRecv` 读入 `setPayInfoId (+0x160)` |

另：之前已实现的 `cs_shop_buy` 0x29D0 现在支持合成商店 6666/50000，以及
`MoneyType 3 徽章 / 6 公会货币 / 9 奥义结晶 / 10 荣誉 / 13 飞行石 / 14 修行积分`
（`Role` 五个新钱包，`role_info` 字段 43/45/46/54/58 回填）。

## 2. 商店模型（catalog 与合成商店）

- `xml/shop/goods` 1336 行无重复 GoodsID；`xml/shop/shop` 的 101 个 ShopId 只认领了
  其中 462 行，剩余 874 行未归属任何表商店：MT2 13 + MT3 24 = 37 归合成神秘商店
  **6666 = 0x1a0a**，MT6 725 归合成公会商店 **50000**（公会货币）。`Catalog::LoadFrom`
  在解析 shop.xml 后按 `goods.shop_id == 0` + `money_type` 补归属，并新增
  `Catalog::ShopGoodsOfShop(shop_id)` 按 goods-id 输出（`ShopGoodsProto` 的 `shop_id`
  供 `cs_shop_buy` 校验；`FindShop` 对 6666/50000 仍为 null，`OnShopBuy` 用虚拟店判断）。
- 6666 的 `sc_shop_refresh` 与 `sc_shop_encounter` 都走 `TK_MysterShopInfo` 分支；
  50000 的 UI 读 `getCurrency(6)` 与 `getUnionCoinRefresh`，两者是同一个字段 `union_coin`。
- 常驻状态：`shop_refresh(role_id, shop_id, refresh_sec)` 保存 6666/50000 的刷新计时，
  `shop_limit_use(role_id, shop_id, use_times)` 保存公会限购 4 档的次数；`Role` 新增
  `shop_refresh_sec / family_limit_uses / dirty`，接入 `SaveRole` 同事务与加载。

## 3. 可达性

- `TK_ShopManager::cs_shop_encounter/cs_shop_refresh` 由商店面板（含 `PM_UnionShop`、
  `TK_ShopMystery`、`PM_ShopPoints`）发送；`TK_ShopMystery::onQuickFreeClick` 明确
  以余额门槛发 `cs_shop_refresh(0x1a0a)`；`PM_UnionShop::onFreshClick` 发 50000。
- `cs_shop_family_limit_*` 由 `PM_UnionShopInfo` 界面组包；种子商店由
  `PM_LayerHomeLandChooseSeed` 使用 6676 的商品表。
- `cs_activity_get_payExt_info` 由 `TK_ShopMain::go2Page` 的 0x70 function 发送，
  预期 0x2793；`PM_ShopPay` 注册该号。

## 4. 断言

- `vertical_slice`：新增 11 条 step，总计 **343 ×2**；覆盖 `shop_encounter`（2 行、
  37/725 goods、刷新时间稳定、门槛 50）、`shop_refresh` 拒绝未知/没钱、6666 成功扣 50
  钻石 + 0x277F 推送、刷新后 encounter 时间、`shop_seed` 5 行、`set_pay_type` 空回包、
  `family_limit_info` 4 行 RewardData、`family_limit_buy` 资金不足/未知行、空
  `role_newLimit_all`、`payExt` 0x2793。
- `persistence_check`：`SCHEMA_VERSION=48`，phase 58 两条 step（共 **225 PASS**）：
  SQL 注入五个钱包 500/7/8/9/10 → 登录快照字段 43/45/46/54/58 回填；公会限购 1/2 各扣
  100/200 并推 0x2778 余额；重复购买拒绝；50000 刷新扣 50 并写 `shop_refresh`；
  SIGKILL 后五个钱包、公会限购次数、刷新计时、邮件/背包和遇到表保持；v38→v48 迁移
  测试 DROP 新表和新列后断言重建默认 0。
