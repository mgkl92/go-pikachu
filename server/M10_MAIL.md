# M10 邮件系统（切片 1：收件箱 / 领取）

反编译对象：`reverse/work/libgame_arm64.so`（客户端 fix27）。所有偏移都是文件偏移
= 虚拟地址。

## 1. 结论速查

| 项 | 事实 |
|---|---|
| 未读数 | `cs_mail_unread_num` **0x2C9C**（空包，`PM_LoadingManager::onEnterGame` 发一次）→ **0x2C9D** |
| 列表 | `cs_mail_info` **0x2C89** `{u8 table}` → **0x2C8A** |
| 领取 | `cs_mail_draw_reward` **0x2C8E** `{u64 mailId}` → **0x2C8F** `{u8 status}` |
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
- `PKQ_MAIL_DEMO=1`：登录时若分类 1 为空，塞一封带 3 个经验果的系统邮件 ——
  真机验收全靠它（客户端自己没有任何“给自己发系统邮件”的入口）。

## 5. 验收

| 判据 | 手段 |
|---|---|
| 三个命令的包体 | `vertical_slice.py` 13d（7 条断言：空收件箱、计数、记录字段、空分类、领取到账、领完消失、重复领取回 2）|
| 邮件跨重启存活、id 不变 | `persistence_check.py` 阶段 8（grant → SIGKILL → 同 id 仍在 → 领取到账 → 再重启不复活）|
| 表结构升级 | 阶段 6（v1 旧库直升 v11）+ `SCHEMA_VERSION=11` |
| **真机** | 2026-11-06，12381（`PKQ_MAIL_DEMO=1`）+ fix27：信封红点 → 系统页 `1` → 列表「系统信息 / 来自: 系统 / 时间」→ 详情正文 + `获得: 经验果实*3` + 图标 `x3` → 领取 → 邮件消失 + 背包 4→7 个经验果 → 重开面板红点清零 |

真机同时确认了几件只能看的事：分类 1 就是「系统」页；tid 0 的固定标题是
「系统信息」；`来自: 系统` 由客户端自己填；`获得:` 段和图标完全由奖励表生成
（表为空则整段不出现）。

## 6. 已知缺口

1. **没有正文换行/颜色**：tid 0 的正文走 `"<prop ffffffff-24>" + content`，
   文本里的 `<prop ...>` 标记可以自己写（`convertToRbfString` 会解析），但没试过。
2. **未读 ≠ 已读**：客户端没有“标记已读”的请求，红点只在领取/删信后才会掉。
3. **附件图标上限**：`updateRewardNode` 只把第一张表（道具）转成图标，精灵表
   不画；要发精灵奖励得先确认真机上怎么显示。
4. **批量领取**（`批量领取` 按钮）没实现，它走的应该是 `cs_mail_draw_reward`
   逐封或另一个命令（`cs_mail_more`/`cs_mail_delete` 在本次范围内没解）。
5. **线上产出渠道**：世界首领/竞技场仍然直接发奖，没有改走邮件。
6. **有效期**：`expire_time` 已落库但服务端不做过期清理（客户端也不看这个字段）。
