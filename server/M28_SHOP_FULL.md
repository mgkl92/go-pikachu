# M28 109 商店补齐（TK_ShopManager / PM_ChargeInterface，schema v48）

> 状态：2026-12-20 协议级 + 持久化断言全绿；2026-12-21 arm64 原 UI 验收通过
> （无代码/schema 变更，仍 v52）。`TK_ShopManager` 剩余 STUB 8 条命令全部换成真实
> handler；`cs_shop_family_limit_*` 在本客户端 readable 无调用点、`0x29EC` 未点支付
> 按钮，保持协议/持久化断言覆盖。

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
- 2026-12-21 原 UI 复核：`TK_ShopMain` 顶部 6 类商店与 `PM_UnionShop` 常规/限时打折；
  `PM_UnionShop::onFreshClick`（限时打折底部刷新按钮）实发 `cs_shop_refresh(50000)`，
  `TK_ShopMystery::onQuickFreeClick`（神秘商店底部刷新按钮）实发 `cs_shop_refresh(6666)`；
  `PM_LayerHomeShop`（种植园→商店）与 `PM_LayerHomeMainStruct::init` 实发
  `cs_shop_seed` 并显示 6676 的 5 行种子（XML price=0）。
- `cs_shop_family_limit_info/lilmit_buy` 在 readable 全量函数中只有 `TK_ShopManager`
  定义与自身收发，`PM_UnionShopInfo` 只是 sc 行模型，没有 UI 调用者；本轮无法从原
  UI 触发，保留 `vertical_slice`/`persistence_check` 覆盖。`cs_shop_set_pay_type` 的
  readable 调用点在充值/PDD 支付链路，本轮未点支付按钮。
- `cs_activity_get_payExt_info` 由 `TK_ShopMain::go2Page` 的 0x70 function 发送，
  预期 0x2793；`PM_ShopPay` 注册该号，2026-12-21 从主城充值入口实收
  `0x2ebc->0x2793` 并二次触发 `0x4895->0x4896`。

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

## 5. arm64 原 UI 验收（2026-12-21）

- 环境：`/tmp/pkq_b7.db` 副本 `/tmp/pkq_b7_m28ui.db`（role 1 `vsh11106` 置
  gold=100000000、diamond=20000、union_coin=1000 并清空 `shop_refresh`/`shop_limit_use`），
  `build/libgame_fix28.so`，`m5_launch.sh` 冷启动 `M5 PASS (error get=0)`。
- 商店面板 + 公会刷新：主城公会 `(888,1722)` → 公会大厅 → 公会商店 `(150,1400)`
  打开 `TK_ShopMain`/`PM_UnionShop`，切「限时打折」显示刷新按钮与 `消耗 50`；
  点刷新实收 `0x29e0 in=2B -> 0x29e1 out=1461B`，日志
  `[world] shop refresh role=1 shop=50000 refresh=1797883348`，推 `0x2778`；
  DB `union_coin 1000->950`、`shop_refresh(1,50000)=1797883348`（now+6h），
  重进面板显示 `950` 与 `05时50分...后刷新`。截图
  `artifacts/b7_20261221/m28_shop_union_panel_20261221.jpg`、
  `m28_union_refresh_20261221.jpg`。
- 神秘商店刷新：顶部「神秘商店」显示 1/1 限购商品；点刷新实收
  `0x29e0 in=2B -> 0x29e1 out=85B`，日志
  `[world] shop refresh role=1 shop=6666 refresh=1797883392`，推
  `0x277d/0x277f/0x27c3`；DB `diamond 20000->19950`、`shop_refresh(1,6666)=1797883392`，
  重进显示 `19950` 与刷新倒计时。截图
  `artifacts/b7_20261221/m28_mystery_refresh_20261221.jpg`。
- 种子列表：主城右滑 → 种植园 `(469,1399)` 进入家园实收 `0x29e7 in=0B -> 0x29e8 out=72B`
  （`[world] shop seed rows=5`）；点左上「商店」打开 `PM_LayerHomeShop`（再次实收
  `0x29e7→0x29e8 out=72B`），列表显示魔法金豆/海星紫晶/神奇果豆/觉醒矿晶/进阶矿晶
  5 行（price=0 与 XML 一致，剩余次数「无限」）。截图
  `artifacts/b7_20261221/m28_seed_shop_20261221.jpg`。
- 支付页刷新 / 启动限次：主城顶部充值 `(965,466)` 打开 `PM_ShopPay`，实收
  `0x2ebc in=0B -> out=4B`（0x2793）并触发 `0x4895 in=4B -> 0x4896 out=8B`
  （日志 `[world] titleboss discount ticket info ... rows=0/0`），8 档充值卡与
  「可用代金券：0」正常渲染；登录加载期自动 `0x2657 in=0B -> 0x2658 out=2B`。
  截图 `artifacts/b7_20261221/m28_pay_page_20261221.jpg`。
- 未达项：`0x29e2/0x29e4` 无原 UI 调用点（协议/持久化断言覆盖），`0x29ec` 未点支付。
- 验收后恢复原 12381 服务与 `/tmp/pkq_b7.db`（`[db] schema at version 52 (was 52)`）。
