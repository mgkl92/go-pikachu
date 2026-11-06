# M9：经济系统（买体力 / 商店 / 邮件）

M8 收口后客户端还有一整套经济入口没有服务端：体力条的「+」、商店的「购买」、
主界面的邮件红点。这份文档按反编译事实逐条记录，切片按「可见收益 / 风险」排序。

## 1. 客户端事实

### 1.1 买体力（已实现）

- 发送端 `TK_RoleData::cs_role_buy_energy @0x1e2fd8c`：命令 **0x2779**，
  请求体 `u8 count`（买几管）。
- 应答端 `TK_RoleData::sc_role_buy_energy @0x1e2fefc`：命令 **0x277A**：

  | 字段 | 说明 |
  |---|---|
  | `u8 status` | 0 = 失败（直接返回）；1 = 成功；其它 → 文案 |
  | `u8 flag` | status 非 0 时才有；0 = 到此为止 |
  | `u16 energy` | status == 1 且 flag != 0 时读，客户端直接覆盖体力条 |
  | `u16 buyTimes` | 同上，已购买次数 |

  注意 status 2..18 走文案表，和 `sc_shop_buy` 是同一套错误码段。

- 价格表 `xml/role_buyenergy`：一个 `<rolebuyenergy>` 块，46 行
  `<energybuy times="N" gold="P"/>`。`times` 是**已购买次数**，`gold` 是这一次的
  钻石价：0..2 = 50、3..4 = 100、5 = 150、6 = 200、7 = 250、8..13 = 300、
  14..17 = 400…（46 行到 times=45）。
- **每管体力值表里没有**：客户端只显示价格，加多少由服务端定。MVP 用
  `kEnergyPerBuy = 120`（一管），允许溢出 `kEnergyCap`。

### 1.2 商店（未实现）

- `TK_ShopManager::cs_shop_buy @0x1e62dfc`：命令 **0x29D0**，
  请求体 `u16 shopId, u16 goodsId, u16 num`；应答 **0x29D1**
  （`sc_shop_buy @0x1e62ffc`）= `u8 status`，1 = 成功（客户端用发送时缓存的
  shopId/goodsId/num 本地更新 `autoAddShopGoodsRealNum`），2..18 = 文案。
- 前置检查 `shopGoodsCanBuy @0x1e61b60`：`[TK_ShopGoodsItem+0x1c]` 是限购上限
  （-1 = 无限）、`+0x20` 是已购数，`bought >= limit` 就买不了。
- 数据表：`xml/shop/shop`（`ShopItem ShopId` + 若干 `GoodsID`）+ `xml/shop/goods`
  （`GoodsItem GoodsID/GoodsName/GoodsType/Star/BuyNum/MoneyType/Price/
  needVipLevel` + 若干 `Reward RewardType/RewardValue/BuyNumOnce/level`）。
  1336 个商品，`RewardType` 0 = 精灵、1 = 道具；`BuyNum` 是限购次数（-1 无限）。
- **`MoneyType` 语义未确认**（`TK_ShopGoodsItem::setCoinType @0x12d938c` 只写
  `+0x38`，`getCoinType` 全被内联）。取值 1/2/3/6/9/10..15，从数据看：
  `MoneyType 6` 是充值档位（40006 魔法金豆 60/120/240/300/600），
  `MoneyType 10` 像钻石（51001 十万金币卖 10），`MoneyType 3` 可能是金币
  （11001 武将招募 38200）。**做购买前必须先钉死这张映射**，否则会扣错货币。

### 1.3 邮件（未实现）

- `cs_mail_unread_num` **0x2C9C**（空体）→ **0x2C9D**
  （`sc_mail_unread_num @0x1d80d2c`）：`u16 n` + `n × u8 unread`，n ≤ 5（五个
  分类），**没有 status 字节**，客户端逐类 `setUnReadCout` 更新红点。
- `cs_mail_info` **0x2C89**（`u8` + `u64`，`kmMailsTable`）→ **0x2C8A**
  （`sc_mail_info @0x1d7fe5c`）：`u8 status`（1 = 成功）、`u8 table`（1..5）、
  `u8 flag`（1 = 有列表）、`TK_MailsOperator::insert`（`u16 n` + n 个 184 字节
  邮件对象）、`u16 n` + `n × u8`（各分类未读数）。
- `cs_mail_draw_reward` **0x2C8E**（`u64 mailId`）→ **0x2C8F**
  （`sc_mail_draw_reward @0x1d8019c`）：`u8 status`，1/其它 = 成功（客户端删除
  邮件），2/3 = 文案。

## 2. 切片

### 切片 1（本轮）：买体力

- `Role::energy_buy_times`（schema v9，`role.energy_buy_times`）。
- `Catalog::EnergyBuyPrice(times)`：`role_buyenergy` 的 46 个价格。
- `OnRoleBuyEnergy`（0x2779）：
  - `count == 0` → status 0。
  - 逐管累加 `EnergyBuyPrice(buy_times + i)`，表里没有价 → status 0（不卖）。
  - 钻石不足 → status 2。
  - 扣钻石、`buy_times += count`、`energy += count * 120`（允许溢出），
    `SaveRole` 内联保存。
  - 回 `1, 1, energy, buy_times`。
- 测试：`vertical_slice` 第 13b 步 4 条（首管 50 钻石、第二管仍 50、第三管
  100 钻石不够回 2、count 0 回 0）；`persistence_check` 阶段 8 加 1 条
  （SIGKILL 后体力/钻石/次数都存活）。

### 后续切片

1. **商店购买**：先钉死 `MoneyType` 映射，再做 `cs_shop_buy` + 限购表
   （`shop_purchase`）。限购上限来自 `goods.BuyNum`。
2. **邮件**：`mail` 表 + 新手礼包 + `cs_mail_unread_num` / `cs_mail_info` /
   `cs_mail_draw_reward`。`TK_MailsOperator::insert` 的 184 字节邮件对象要先解。
3. **充值**：`MoneyType 6` 的 735 个商品是充值档位，单机服可以全部按「不可用」
   拒绝，或做成「点击即发货」的假充值。

## 3. 验收

| # | 切片 | 断言 | 状态 |
|---|---|---|---|
| 1 | 买体力 | 首管 50 钻石、体力 +120、次数 +1、SIGKILL 存活 | ✅ 第 13b 步 / 阶段 8 |
| 2 | 商店购买 | — | 待做 |
| 3 | 邮件 | — | 待做 |
