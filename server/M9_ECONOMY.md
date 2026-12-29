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

### 1.2 商店（切片 2 已实现）

- `TK_ShopManager::cs_shop_buy @0x1e62dfc`：命令 **0x29D0**，
  请求体 `u16 shopId, u16 goodsId, u16 num`；应答 **0x29D1**
  （`sc_shop_buy @0x1e62ffc`）= `u8 status`，1 = 成功（客户端用发送时缓存的
  shopId/goodsId/num 本地更新 `autoAddShopGoodsRealNum`），2..18 = 文案；
  0 和 >18 落到通用文案 `60000002`。
- **限购同步**：`cs_shop_buy_num` **0x29CD**（空体，只在
  `PM_LoadingManager::onEnterGame` 发一次）→ **0x29CE**
  （`TK_ShopManager::sc_shop_buy_num @0x1e62cc8`）：`u16 n` + n 条
  `{u16 shopId, u16 goodsId, u16 bought, u16 被读后丢弃, u8 refreshType}`；
  `bought` 写进 `TK_ShopGoodsItem+0x20`（`updateShopGoodsRealNum`），
  `refreshType` 写 `+0x34`（`setRefreshType`），商品表里没有这一列所以恒 0。
- 前置检查 `shopGoodsCanBuy @0x1e61b60`：`[TK_ShopGoodsItem+0x1c]` 是限购上限
  （`BuyNum`，-1 = 无限）、`+0x20` 是已购数，`bought >= limit` 就买不了；
  `+0x38` 是 `MoneyType`、`+0x39` 是 `needVipLevel`、`+0x24` 是 `price`。
- 状态码语义来自 `xml/description/shopresult` 的 `Type`：1 成功、2 元宝不足、
  3 银两不足、4 声望不足、5 积分不足、6 其它货币不足、7 vip等级不足、
  8 购买次数超过上限、9 不拥有奇遇商店、10 位置错误。
- 数据表：`xml/shop/shop`（`ShopItem ShopId` + 若干 `GoodsID`）+ `xml/shop/goods`
  （`GoodsItem GoodsID/GoodsName/GoodsType/Star/BuyNum/MoneyType/Price/
  needVipLevel` + 若干 `Reward RewardType/RewardValue/BuyNumOnce/level`）。
  1336 个商品，`RewardType` 0 = 精灵、1 = 道具；`BuyNum` 是限购次数（-1 无限）。
- **`MoneyType` 已钉死**（`TK_ShopGoodsItem::setCoinType @0x12d938c` 只写
  `+0x38`，`getCoinType` 全被内联，所以换了两条别的证据）：

  1. `TK_ShopSubItem::onResetWnd @0x1e74d64` 把 `+0x38` 直接喂给
     `TK_GameInfo::GetConfigValue("currency.xml", coinType, "Icon"/"Name")`
     （`0x1c7eca0`，签名 `(std::string file, unsigned short id, std::string
     field)`），也就是**商品卡上的货币图标和名字就是按 `MoneyType` 查
     `xml/description/currency` 的 `Type`**。
  2. `TK_RoleData::getCurrency(kmCurrency_Type) @0x1e2f7c8` 对 1..9 做跳转表
     （switch 表在 `0x23fea60`，9 个字节，`b.ls` 卡 `type-1 <= 8`，5/7/8 直接
     返回 0），每个分支读的字段与 getter 对得上：

  | `Type` | 名称（currency.xml） | 角色字段 | getter |
  |---|---|---|---|
  | 1 | 钻石 | `+0x88` | `getGold` |
  | 2 | 金币 | `+0x78` | `getCoin` |
  | 3 | 徽章 | `+0x80` | `getReputation` |
  | 4 | 积分 | `+0x90` | `getGoldUsed` |
  | 5 | 勇气 | —（返回 0）| — |
  | 6 | 公会货币 | `+0x94` | `getUnionCoin` |
  | 7/8 | （表里没有）| —（返回 0）| — |
  | 9 | 奥义结晶 | `+0x98` | `getResolveCoin` |
  | 10 | 荣誉 | `+0x9c` | `getHonor` |
  | 11 | 竞技场奖章 | `+0xa0` | `getPvpPoint` |
  | 12 | 砸蛋积分 | — | — |
  | 13 | 飞行石 | `+0x1a0` | `getFlyStone` |
  | 14 | 修行积分 | `+0xa4` | `getPracticelandScore` |
  | 15 | 精灵印记 | `+0xa8` | `getPetCoin` |
  | 16 | 联盟金币 | — | — |

  数据侧也全部对得上：`22001` 装备店（`MoneyType 2`）卖 500 金币的量产武器，
  `21001` 将帅之才店（`3`）用徽章，`21000` 公会固定店（`6`）用公会货币，
  `50001` 卡洛斯（`10`/`13`）用荣誉/飞行石，`53002` 积分店（`12`）用砸蛋积分。
  → **不要**再把 6 当成“充值档位”：那批 `40001 钻石 / 40006 魔法金豆` 根本没被
  任何 `ShopItem` 引用（1336 个商品里 874 个没进任何店），充值走 `xml/shop/pay`
  那几张表，和 `cs_shop_buy` 无关。

### 1.3 邮件（→ 见 `M10_MAIL.md`，切片 1 已落地）

> 邮件已独立成 M10：`sMailCell` 的逐字段布局、tid 0 的渲染路径、真机截图都在
> `M10_MAIL.md`。下面这段只保留协议结论，细节不再维护。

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

### 切片 2（本轮）：商店购买

- 目录层：`ShopGoodsProto`（`id/shop_id/name/goods_type/star/limit/money_type/
  price/need_vip/rewards`）+ `ShopProto`（`id/name/goods_ids`），
  `Catalog::FindShop` / `FindShopGoods`。载入 101 个店、1336 个商品（商品 id
  全局唯一，且 874 个商品不属于任何店，`cs_shop_buy` 也买不到）。
- 货币：切片 2 先建模 `MoneyType 1/2/11`（钻石/金币/竞技场奖章），后续切片补齐
  3 徽章（走 shopresult 4「声望不足」）、6 公会货币、9 奥义结晶、10 荣誉、
  13 飞行石、14 修行积分；仍未建模并向 `OnShopBuy` 返回 status 6「其它货币不足」
  并打日志说明的是 4 积分、12 砸蛋积分、15 精灵印记、16 联盟金币。11 号是
  `M13_ARENA.md` §4.1 的竞技场商店（`xml/shop/shop` 20000 的 30 个商品全部用它），
  余额字段就是 `role.pvp_point`，没有新增列。
- `OnShopBuy`（0x29D0）：店/商品不匹配或 `num == 0` → 0；`BuyNum` 超限 → 8；
  `needVipLevel > 0`（角色 vip 恒 0）→ 7；货币不足 → 2/3；其余货币 → 6；
  通过则扣钱、按 `num` 倍发奖（`20007/20008` 走角色字段，其余进背包，
  `RewardType 0` 加精灵）、`RecordShopPurchase`、`SaveRole`、回 1。
- `OnShopBuyNum`（0x29CD）：把 `shop_purchase` 里的非零行按 goods id 排序后
  下发（店 id 从目录反查），`limit` 那格发 `BuyNum`（-1 → 0xFFFF）。
- 表：`shop_purchase(role_id, goods_id, bought, updated_at)`，schema v10。
- 两个防线：奖励条数用 u64 乘完再卡 `UINT32_MAX`（`price 0` 的种子店否则可以
  用一个巨大 `num` 把 `BuyNumOnce*num` 溢成便宜货）；`num` 走 int64 算价。

### 后续切片

1. ~~邮件~~：已落地，见 `M10_MAIL.md`（`mail` 表 schema v11 + 三个命令 +
   `PKQ_MAIL_DEMO` 探针；剩批量领取、线上产出渠道、精灵附件图标）。
2. **其余货币**：徽章 (3) / 积分 (4) / 公会货币 (6) / 奥义 (9) / 荣誉 (10) /
   砸蛋积分 (12) / 飞行石 (13) / 修行积分 (14) / 精灵印记 (15) / 联盟金币 (16)
   —— 切片 2 当时这些槽位都写 0；后续切片已把 3/6/9/10/13/14 接入角色快照与商店，
   余 4/12/15/16 仍未建模，要先有产出（任务/活动/副本）才有可花的余额。~~竞技场奖章 (11)~~ **已接**：产出由 13.2 的
   竞技场胜场给，花在竞技场商店（ShopId 20000），见 `M13_ARENA.md` §4.1。
3. **充值**：`xml/shop/pay` 的 8 个档位 + 未被任何店引用的 `40001..40005`
   钻石商品；单机服可以全部拒绝，或做成「点击即发货」的假充值。
4. **真机**：金币/钻石店与竞技场商店均已验（后者见 `M13_ARENA.md` §5）。
5. ~~购买后的背包推送~~ **已做**：`cs_shop_buy` 只回一个 status，客户端也不会重发
   `cs_item_bag`（0x2969），所以 `OnShopBuy` 发完奖励后跟一帧
   **`0x2975 sc_item_new`**（增量、不清包，布局见 `PROTOCOL_REAL.md` 「追加五」）。
   `0x2984` 不要拿来刷：`sc_item_bag` 会先清空所有 `ItemData`，正开着的面板会拿到
   野指针。邮件/道馆/星级箱/boss 箱的领取也走同一个 `World::PushItems`。

## 3. 验收

| # | 切片 | 断言 | 状态 |
|---|---|---|---|
| 1 | 买体力 | 首管 50 钻石、体力 +120、次数 +1、SIGKILL 存活 | ✅ 第 13b 步 / 阶段 8 |
| 2 | 商店购买 | 500 金币买 12001 → 背包多 10613、`0x29CE` 回 1/1、重买回 8、公会货币回 6、钻石不足回 2、VIP 回 7、未知商品回 0、SIGKILL 存活 | ✅ 第 13c 步 / 阶段 8 |
| 2b | 竞技场商店 | 30 奖章买 52003×2 → `pvp_point` -60、背包 20018 +2、`0x27C3` 同步、`0x29CE` 出现 (20000,52003,2)、`0x2975` 报的 stack 等于背包、100 万奖章商品回 6、错店号回 0、SIGKILL 存活 | ✅ 第 20b 步 / 阶段 17 + 真机（`M13_ARENA.md` §5）|
| 2c | 领取后道具同步 | 邮件领取后 `0x2975` 带的 (item, count) 等于背包里的新数量 | ✅ 第 13d 步 |
| 3 | 邮件 | 空箱 → 计数 → 记录字段 → 领取到账 → 领完消失 → 重复领取回 2、SIGKILL 存活且 id 不变、领完不复活 | ✅ 第 13d 步 / 阶段 8 + 真机（`M10_MAIL.md` §5）|
