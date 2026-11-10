# M10 邮件系统（切片 1：收件箱 / 领取；切片 2：批量领取 / 删除；切片 3：线上产出渠道）

反编译对象：`reverse/work/libgame_arm64.so`（客户端 fix27）。所有偏移都是文件偏移
= 虚拟地址。

## 1. 结论速查

| 项 | 事实 |
|---|---|
| 未读数 | `cs_mail_unread_num` **0x2C9C**（空包，`PM_LoadingManager::onEnterGame` 发一次）→ **0x2C9D** |
| 列表 | `cs_mail_info` **0x2C89** `{u8 table}` → **0x2C8A** |
| 领取 | `cs_mail_draw_reward` **0x2C8E** `{u64 mailId}` → **0x2C8F** `{u8 status}` |
| 批量领取 | `cs_mail_draw_all` **0x2CB6**（空包）→ **0x2CB7** `{u16 n, n × p_reward}`，n=0 时末尾再一个 `u8`（2 = 「没有邮件可领取了」）|
| 删除 | `cs_mail_delete` **0x2C90** `{u64 mailId, u8 table}` → **0x2C91** `{u8 status}`，1 = 成功、2 = 不存在、3 = 不能删除（`mail_delete_result`）|
| 邮件对象 | 客户端 `sMailCell` 184 字节（`0xb8`），线上紧凑编码（见 §3） |
| 分类 | `kmMailsTable` 1..5；真机标签页 = **系统 / 邀请请求 / 私人**（1 = 系统）|
| status | 1 = 成功；2 = 「该邮件不存在、或者已被领过了」（同时删行）；3 = 只弹提示不删行 |
| 模板 | `xml/email_system` 269 条 `tid`；**tid 0 = 无模板**，客户端用固定标题「系统信息」+ 自带正文 |

## 2. 三个命令的解析（客户端侧证据）

### 2.1 `sc_mail_unread_num` @0x1d80d2c

```
u16 n                 # n > 5 的部分被忽略（循环里 cmp w19,#5 就退出）
n × u8                # 下标 0..4 = 分类 1..5；写进 TK_MailsOperator::setUnReadCout
```

### 2.2 `sc_mail_info` @0x1d7fe5c

请求 `cs_mail_info` @0x1d7fc28 是 **`{u8 table, u64 cursor}`**：`cursor` = 客户端当前
该分类里第一封信的 id（没有则 0），是增量同步的游标；服务端不看它、整箱回即可
（`insert()` 按 id 去重，重复下发无害）。真机抓到的 `in=9B` 就是 1 + 8。



```
u8 status             # 不是 1 就直接返回（后面的字节全丢）
u8 table              # 1..5，index = table-1 选 TK_MailsOperator 实例（越界有 assert）
u8 flag               # 1 才调 insert()，其它值只是不刷新列表
u16 n + n × 邮件记录   # TK_MailsOperator::insert @0x1d8b48c
u16 n + n × u8        # 各分类未读数，同 0x2C9D
```

### 2.3 `sc_mail_draw_reward` @0x1d8019c

```
u8 status
  status == 3 -> 弹 xml/description/mail_rewardget_result 的 Type 3 文案，保留邮件
  status == 2 -> 弹 Type 2 文案，然后删邮件
  其它(含 1)  -> 直接删邮件（无提示）
删邮件用的是 TK_MailData+0x48（= 发请求时缓存的 mailId），所以服务端只回一个字节
就够，不用回显 id。
```

### 2.4 `cs_mail_draw_all` (0x2CB6) / `0x2CB7`

`批量领取` 按钮 = `TK_MailMainView::onOneKeyClick` @0x1d86910：它 new 一个
`SerBuffer`，只写 `u8 0` + `u16 0x2CB6`，**没有任何参数**（不区分分类，也不带
邮件 id）。应答在 `TK_MailMainView::onServerMsgRecv` @0x1d874a8 的 0x2CB7 分支：

```
removeALLMessage()            // 先把本地列表清空，不管服务端回了什么
u16 n
n × TK_RewardData::create(buf)
  -> convert2TemplateValueArray -> TK_LayerRewardMore::create(array) + setCallBack
if n == 0:
  u8 status                   // 2 -> 「没有邮件可领取了！」
```

也就是说：服务端把整批奖励**聚合成一个 p_reward 块**回过去，客户端就弹一次
「恭喜主人获得」；回 0 块 + `2` 才是“没有可领”的提示。这条分支不发
`cs_mail_info`，所以面板空白/红点不刷新是客户端自己的流程，重开面板才回正。

`p_reward` = `TK_RewardData::init` @0x1e2c97c 读的那块（**和 §3 的邮件记录无关**）：

```
u32 ×5   coin(+0x18 金币) roleExp(+0x1c) gerExp(+0x20) gold(+0x24 钻石) reputation(+0x28)
u16 n_items, n_items × {u16 typeId, u16 level, u8 rank, u16 num}
u16 n_gers,  n_gers  × {u16 typeId, u16 level, u16 star}
```

同一个编码也是 `PM_RewardInfo::Read` @0x11e9adc 的格式（战斗奖励、关卡预览都在
用它），所以服务端只有一份 `WriteRewardInfo`。注意游戏里的措辞：
`coin` = 金币、`gold` = 钻石 —— 正好和 `role.gold`/`role.diamond` 反着来。

### 2.5 `cs_mail_delete` (0x2C90) / `sc_mail_delete` (0x2C91)

`TK_MailSubItem::OnClickDelete` @0x1d8976c → `TK_MailData::cs_mail_delete`
@0x1d80380 写 `u8 0` + `u16 0x2C90` + `u64 mailId` + `u8 queryMailTabel(mailId)`，
请求 id 0x2C91。`sc_mail_delete` @0x1d80570：

```
removeALLMessage()  // 注意：清的是全部，不只是这一封
u8 status -> TK_GameInfo::ShowWndTipLite("mail_delete_result.xml", status)
removeMailEl(mailId)
```

status 只影响提示文案，**邮件在客户端一律被删掉**。所以服务端回 3（不能删除）
只会让列表和服务端不一致（下次 `cs_mail_info` 又冒出来），服务端只用 1 / 2。

真机两次确认了按钮的分布（见 §5）：系统邮件详情页只有**一个**按钮 —— 有奖励时
文案是「领取」（`OnClickTake`），**没奖励时文案是「关闭」但绑的仍是
`OnClickDelete`**，点下去就发 `0x2C90`。标题栏右上角的 ✕ 只关窗、不发任何请求。

## 3. `sMailCell` 线上编码（`TK_MailsOperator::insert` @0x1d8b48c 逐字段读出）

```
u64  id                -> +0x00   （sort/lowerByTime 拿它当排序键，query 也用它）
u8   kind              -> +0x08   （2 = 好友类邮件，标题走另一套文案；服务端发 0）
u32  ?                 -> +0x0c   （非 0 时 PM_LayerSystemMailDetail 跳过标题/正文回退）
str  title             -> +0x10   （u16 len + bytes，无 NUL）
str  content           -> +0x18
u32  send_time         -> +0x20   （列表行的时间，NSGameHelper::getDataTimeByUnixStamp）
u16  tid               -> +0x24   （queryMailDataByMailTid 查 xml/email_system）
u16  n_params + 参数    -> +0x28   （ParamListParser::parseParamList @0x1120a38）
u16  has_reward        ->         （0 = 两张奖励表都不占字节）
  u16 n_items, n_items × {u16 itemId, u32 count}      -> std::map<u32,u32> @+0x48
  u16 n_gers,  n_gers  × {u16 gerTypeId, u32 count}   -> std::map<u32,u32> @+0x78
u32  ?                 -> +0xac
u8   ?                 -> +0xb0
```

要点：

- 两个奖励表就是 `sMailReward`（`mailRewardConvert2ValueTemplateArray` @0x1141200
  把它按 type 1/2 转成图标：第一张表 = 道具，第二张 = 精灵）。`updateRewardNode`
  @0x1819bd4 只用第一张表判断“有没有奖励”，所以两张都要发。
- `insert()` 先 `remove(同 id)` 再 append，最后 `sort()` —— 重复 id 是安全的，
  顺序由 id 决定，服务端按 id 升序发即可。
- 参数表本身有格式（`u16 n`，每个参数 = `u16 kmParamType` + 该类型的
  `getSize()` 长度前缀 + 原始字节，类型 0xF1..0xF6 = Bool/Int8/Int16/Int32/Int64/
  String），但**服务端一个参数都不发**（`n=0`）：模板正文里的 `@(i)@` 才需要它。
- **tid 0** 是最省事的一条路：`queryMailDataByMailTid` 返回空，
  `PM_LayerSystemMailDetail::onResetWnd` 走回退分支 —— 标题固定「系统信息」，
  正文 = `"<prop ffffffff-24>" + content`，正好让服务端自己写文案（真机已验证）。
  代价是标题不可定制：要换标题得挑 `email_system` 里现成的 tid，并给出参数表。

## 4. 服务端实现（切片 1）

- `Mail`（`domain.hpp`）：`id/box/tid/title/content/send_time/expire_time/is_read`
  + `items`/`gers` 两个 `{id,count}` 列表；`Role::mails`（按 id 升序）+
  `mails_removed`（领取时记下待删 id，和奖励落在同一个事务里）。
- schema **v11** `mail(id AUTOINCREMENT, role_id, box, tid, title, content,
  send_time, expire_time, is_read, items, gers, created_at)`；奖励表存成
  `"id:count,id:count"` 文本（一条邮件最多几行，用 `sqlite3` 直接看得懂）。
  id 一旦落库就不再变 —— 客户端是拿 id 来领的，重编号会让邮件永远领不到。
- `OnMailUnreadNum` / `OnMailInfo` / `OnMailDrawReward`：见 `world.hpp` 的常量块。
  `unread` 直接按“该分类还有几封信”算（客户端没有 `cs_mail_read`，服务端无从
  知道“已打开未领取”，先按未领 = 未读处理）。
- 领取 = `GrantRewards`（20007 金币 / 20008 钻石 / 其余进背包）+ 精灵入队 +
  `RemoveMail` + `SaveRole` 一次事务。
- 测试钩子 `0xF004 kCmdMailGrant`（仅本地测试/真机验证用）：`{u8 box, u16 tid,
  str content, u16 itemId, u32 itemCount}` → `{u8 status, u64 mailId}`。
  线上邮件来源（世界首领、竞技场结算）以后可以直接 `Role::AddMail`。
- `OnMailDrawAll`（切片 2）：遍历所有分类里“有奖励”的邮件，把道具/货币按 id
  合并（20007/20008 累加进回包的 `coin`/`gold` 两个计数器，其余进 `items`），
  `GrantRewards` 一次入账，再 `RemoveMail` + `SaveRole`。回包固定 1 个
  `p_reward` 块 + 末尾 `u8 1`；一封可领的都没有时回 `u16 0` + `u8 2`。
- `OnMailDelete`（切片 2）：`{u64 id, u8 table}` 里的 table 只是 id 所在的分类，
  真正的键是 id；删到了回 1，没删到（已领/已删）回 2。
- `PKQ_MAIL_DEMO=1`：登录时若分类 1 为空，塞两封系统邮件 —— 一封带 3 个经验果，
  一封没奖励（真机上「删除」只对有权限的邮件出现，见 §6）。真机验收全靠它
  （客户端自己没有任何“给自己发系统邮件”的入口）。

## 5. 验收

| 判据 | 手段 |
|---|---|
| 三个命令的包体 | `vertical_slice.py` 13d（7 条断言：空收件箱、计数、记录字段、空分类、领取到账、领完消失、重复领取回 2）|
| 批量领取 / 删除 | `vertical_slice.py` 13e（7 条断言：删除成功且计数归零、重复删除回 2、两封待领计数=2、批量领取合并成一个 p_reward 块且背包到账、领完清空、二次批量领取回 `u16 0`+`u8 2`）|
| 邮件跨重启存活、id 不变 | `persistence_check.py` 阶段 8（grant → SIGKILL → 同 id 仍在 → 领取到账 → 再重启不复活；再 grant → 删除 → SIGKILL → 仍是删掉的状态）|
| 表结构升级 | 阶段 6（v1 旧库直升 v11）+ `SCHEMA_VERSION=11` |
| **真机** | 2026-11-06，12381（`PKQ_MAIL_DEMO=1`）+ fix27：信封红点 → 系统页 `1` → 列表「系统信息 / 来自: 系统 / 时间」→ 详情正文 + `获得: 经验果实*3` + 图标 `x3` → 领取 → 邮件消失 + 背包 4→7 个经验果 → 重开面板红点清零 |

切片 2 的真机验收（2026-11-07，同一环境，两封演示邮件）：

| 操作 | 结果 |
|---|---|
| 打开邮箱 | 系统页两行、红点 `2` |
| 按「批量领取」 | 「恭喜主人获得」弹窗 + 经验果实*3 + `确定`；DB 里带奖励那封消失、背包 7→10 |
| 关弹窗后看列表 | **整列表被清空**（客户端 `removeALLMessage` 的副作用），红点仍显示 2 |
| 关面板重开 | 剩 1 封、红点变 `1`（`cs_mail_info` / `cs_mail_unread_cnt` 重新拉过） |
| 再按「批量领取」 | 「没有邮件可领取了！」提示，DB 不变 |
| 打开无奖励那封的详情 | 只有一个按钮「关闭」，点下去客户端发 `0x2C90`（9 字节 `{u64 id, u8 box}`），服务端回 1 → 邮件从列表和库里都消失 |
| 详情右上角 ✕ | 只关窗，不发请求（与上面的「关闭」不是同一个节点） |

真机同时确认了几件只能看的事：分类 1 就是「系统」页；tid 0 的固定标题是
「系统信息」；`来自: 系统` 由客户端自己填；`获得:` 段和图标完全由奖励表生成
（表为空则整段不出现）。

## 6. 已知缺口

1. **没有正文换行/颜色**：tid 0 的正文走 `"<prop ffffffff-24>" + content`，
   文本里的 `<prop ...>` 标记可以自己写（`convertToRbfString` 会解析），但没试过。
2. **未读 ≠ 已读**：客户端没有“标记已读”的请求，红点只在领取/删信后才会掉。
3. **附件图标上限**：`updateRewardNode` 只把第一张表（道具）转成图标，精灵表
   不画；要发精灵奖励得先确认真机上怎么显示。
4. **批量领取后红点会滞后**：0x2CB7 分支先 `removeALLMessage` 再去拉数据，所以
   领完必须重开面板才一致；服务端这边一领完就删信，没有别的手段。
5. **「关闭」= 删除**：fix27 的详情页只有一个按钮，无奖励时写着「关闭」却绑
   `OnClickDelete`，玩家以为只是关窗、实际邮件被删掉了（真机确认，非服务端问题）。
   带同意/拒绝/回复按钮的是好友/邀请那类邮件，本次没碰。
6. **`cs_mail_more`（0x2CA6）还是桩**：请求体也是 `{u8 table, u64 cursor}`（9 字节，
   真机抓到），桩回一个空页 `{0,0,u16 0,0}`，客户端会退回去重发 `cs_mail_info`。
   我们的列表一页就够，所以只是“翻页无定义”，不影响正常流程。
7. ~~**线上产出渠道**：世界首领/竞技场仍然直接发奖，没有改走邮件~~ **已落地**
   （切片 3，见 §7）：竞技场每日排名奖励 + 世界首领赛季结算改走邮件。
8. **有效期**：`expire_time` 已落库但服务端不做过期清理（客户端也不看这个字段）。
9. **精灵附件不画图标**：批量领取会把精灵塞进回包的精灵表（`{typeId, level,
   star}`，按数量展开），但 `updateRewardNode` 只用第一张表，真机看不到。
10. **奖励表里的 `20006` 现在算货币**：`GrantRewards` 把 `20006`（徽章）和
    `20041`（竞技场奖章）记到 `role.badge` / `role.pvp_point`，不再进背包；受影响的
    只有 `xml/chapter/chapterreward`（星级宝箱）与 `xml/shop/goods` 的 `52013`
    （竞技场商店「1000徽章」，`MoneyType 11` 135 奖章换 1000 徽章），两处都是
    货币兑换，真机邮件详情里 `徽章*20 / 钻石*80 / 竞技场奖章*20` 三个图标都画出来了。

---

## 7. 切片 3：线上产出渠道（2026-11-10）

**问题**：邮箱在切片 1–2 里只有 `PKQ_MAIL_DEMO` 这一个来源。线上真正产出的两笔
奖励都直接进角色字段，而且其中两笔根本领不到：

- **竞技场每日排名奖励**：面板画着「今日奖励 80 钻石 / 20 / 20」+「距离下次领奖」
  倒计时，但客户端**没有领奖命令**（`M13_ARENA.md` §6.3：0x2A35 只读一个 `u8`，
  3 = 进战报）。
- **世界首领赛季结算**：赛季到期时 `RollNanmSeasonIfDue` 直接清榜，没点过宝箱
  （`cs_nanm_get_reward` 0x30A4）的角色，那份 `reward_gold` 就没了。

**实现**（`world.cpp` / `world.hpp`）：

- `World::DeliverMail(role_id, mail, source)` 是**唯一入口**：补默认值（box 1、
tid 0 = 系统信息、`send_time`、30 天有效期），落库并打一行
`[world] mail delivered role=.. source=..`。角色已加载就走 `Role::AddMail` +
`SaveRole`（内存里的邮箱立刻一致）；**没加载就走 `Repository::InsertMail`**
（只写 `mail` 一行，不把整个角色拖进事务）—— 赛季结算是在没人登录时发生的。
- `World::SettleRoleMailbox(role)`：`arena_daily`（`role.pvp_day/pvp_used`，v17）
  带的日期不是今天、且 `used > 0` 时，把「排名 / 战斗场次 / 80 钻石 + 20 竞技场
  奖章 + 20 徽章」寄到分类 1，然后**把该行写成今天 + `used = 0`**（=「今天的额度
  一次没用」，天然幂等，下一场也从满 15 开始）。登录路径（`OnLogin` /
  `EnsureRoleBound`）和 1 Hz tick 都调，所以离线的那一天也算数。
- `World::SettleNanmSeasonBoard()`：`RollNanmSeasonIfDue` 清榜**之前**按伤害排序，
  给每个 `damage > 0 && !claimed` 的角色寄一封「第 N 名 / 累计伤害 / 未领取的宝箱
  奖励 X 金币」（X = `world_boss_season.reward_gold`），再 `ResetWorldBoss()`。
- `GrantRewards` 新增两个货币映射：**`20006` → `role.badge`**、**`20041` →
  `role.pvp_point`**（两者都是 `xml/item` 里的 Type 19 行，同时又是客户端
  currency 3 / 11 的槽位 `+0x80` / `+0xa0`）。没有这两条，邮件根本没法发奖章/徽章。
  星级宝箱的回包同步把 `granted.badge` 写进 `p_reward_info2` 的 reputation 字段。
- `OnMailDrawAll`：徽章进 `p_reward` 的 reputation 计数，竞技场奖章没有对应字段，
  作为一条 `(20041, n)` 道具行随 `items` 发（弹窗按道具图标画）。

**验收**：

| 位置 | 断言 |
|---|---|
| `vertical_slice.py` 13h | `20006` 邮件领取后 `role.badge +25`、`0x277D` 推的徽章等于快照、背包里没有 `20006`；`20041` 邮件领取后 `pvp_point +7`、`0x27C3` 推送跟上、背包里没有 `20041`；批量领取回包 `reputation = 4` + 道具行 `(20041, 6)` |
| `persistence_check.py` 阶段 18 | 把 `pvp_day` 改成昨天、`pvp_used = 5` → 重启登录：分类 1 出现一封 `[(20008,80),(20041,20),(20006,20)]` 的「竞技场每日结算」邮件、`剩余次数` 回 15；领取后钻石 +80 / 徽章 +20 / 奖章 +20 且邮件消失；SIGKILL 后不重发、余额不丢；「昨天但一场没打」不发信 |
| `persistence_check.py` 阶段 19 | 打一场（`damage > 0`、`claimed = 0`）→ 把 `end_time` 改成过去 → 重启：赛季翻篇、榜单清空、分类 1 出现 `[(20007, reward_gold)]` 的「世界首领赛季结束」邮件；领取后金币 +`reward_gold`；`claimed = 1` 的宝箱不会二次发信 |
| **真机**（2026-11-10，12381，新二进制 + 冷启动）| ① 库 `pvp_day = 20261109 / pvp_used = 4` → 冷启动登录后**信封红点自己亮了**，系统页第一封 `2026-11-10 11:15:50`；详情正文「竞技场每日结算：排名 1996，战斗 4 场。今日奖励 80 钻石、20 竞技场奖章、20 徽章。」+ `获得: 徽章*20;钻石*80;竞技场奖章*20;` **三个图标都画出来了**；`领取` 后服务端 `mail claim role=1 mail=8 items=0 gold=7194 diamond=9480 badge=720 medal=100`，顶栏钻石 9400→**9480**、徽章 700→**720**。② 真机打一场世界BOSS（`造成伤害 1.04千`，库 `world_boss = (1,vsh11106,1042,0)`，**不点宝箱**）→ 停服把 `end_time` 改成过去 → 再冷启动：启动日志 `mail delivered role=1 mail=9 source=nanm-season` + `world-boss season settlement mailed 1 of 1 participants` + `board reset`（**离线投递**，走的是 `InsertMail`）；邮箱里那封正文「世界首领赛季结束：第 1 名，累计伤害 1042。未领取的宝箱奖励 5000 金币已存入邮箱。」+ `金币*5000`；`领取` 后顶栏金币 **7.19千 → 12.29千**（库 `role.gold 7194 → 12298` = 7194 + 104 那场战斗 + 5000 宝箱）。|
