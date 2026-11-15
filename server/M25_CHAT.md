# M25 世界聊天（L2：客户端自己的世界面板）

> 状态：2026-11-15 收口。服务端 0x3139/0x3140/0x3141 全通；客户端
> `PM_TalkDataSource::createWorldMsgPanel` 被工具拉起来后，原 `PM_LayerMsgPanel`
> 能收到推送的 `0x3141` 并画出聊天行。截图
> `artifacts/chat_panel_world_20261115.png`。

## 1. 范围

`cs_talk_world 0x3139`（`u8 channel, string text` → `0x313a u8 status`）和
`cs_talk_recent_list 0x3140`（`u8 channel` → `0x3141`）。频道 1 = 世界，
2 = 公会；其它值不处理。环只活在内存（`kTalkRingSize = 20`，不落库）。

`0x3141` 有两个用途：

* `0x3140` 的**回包**：整个环（`u8 channel, u16 n, n × row`），客户端打开面板时
  一次灌满；
* 服务端 tick 线程的**广播**：只带**新增的行**（`n = 1`）。客户端
  `sc_talk_recent_list` 只 append、不去重，推整个环会让原面板出现重复行
  （第一版就是这样，`vertical_slice` 29b 现在把 `len(delivered) == 1` 当判据）。

拒绝码：`2 空 / 3 超长(>120) / 4 频道非法 / 5 公会频道无公会`。

## 2. 客户端数据源

`PM_TalkDataSource` 的构造 `@0x1bf3f7c` 会用
`SocketClient::registerResponseObject(cmd, {8, 1}, owner)` 注册 `0x3141/0x313a`。
这个 build 里 `vtable+8` 没有 relocation（是 null），且回调签名还是旧的
`(int, SerBuffer*)`，而 dispatcher 现在是 `(CCNode*, SocketResponse*)`；直接让它
注册，第一条消息就会在 `dispatchResponseCallbacks` 里 SIGSEGV（pc = 0）。

因此工具先 `unregister(0x3141/0x313a, ds)`，再在 `mmap` 出来的 RWX 页里装一个
ARM64 thunk：

```
ldr x3, [x2, #0x18]   ; SocketResponse->buffer (SerBuffer*)
mov w4, #5
str w4, [x3, #0x20]   ; pos = 5，跳过 [u16 total][u8 kind][u16 cmd]
mov x1, x3
movz/movk x16, <sc_talk_recent_list>
br x16                ; tail call，保留 dispatcher 的 LR
```

`sc_talk_recent_list @0x1bf4454` 自己读 `u8 channel, u16 n`，再对每行调
`PM_TalkMessage::read @0x1cf48c0`，**不重置/不跳 5 字节**；所以 thunk 负责把
`pos` 放到 payload。

## 3. PM_TalkMessage 行布局（重要）

字段名按客户端 getter 的偏移核对，不能按“read 顺序猜”：

| off | type | getter | 说明 |
| --- | --- | --- | --- |
| +0x18 | u8 | getChannel | 行频道 |
| +0x20 | string | getRoleName | 角色名 |
| +0x28 | string | **getMessage** | **正文**（不是 familyName） |
| +0x30 | u8 | getRoleTitle | `setRoleIcon` 用；0xFF = 无 |
| +0x38 | u64 | getTimeStamp | Unix **秒** |
| +0x40 | u32 | getRoleID | 这里是 u32 |
| +0x44 | u8 | getFamilyTitle | 称号模板 id；0xFF = 无 |
| +0x48 | string | getFamilyName/getLocation | 公会名等 |
| +0x50 | u32 | getHead | 头像 id |
| +0x54 | u8 | getIsMail | |
| +0x55 | u8 | getVip | |

两个坑：

1. **第二个 string 是正文**。旧实现把 `family_name` 写在第二个、`text` 写在
   第三个，客户端 `getMessage` 读到的就是空的公会名，面板上只剩角色名。
2. **`familyTitle` / `roleTitle` 必须发 `0xFF`**。`obj_chat_unit1.ccbi` /
   `obj_chat_unit2.ccbi` 都没有 `m_pTitle` 成员；`PM_NodeMsgUnit::onResetWnd`
   在 `TK_TitleManager::getTitleByID(id)` 非空时会 `m_pTitle->setString(...)`，
   而 `m_pTitle` 恒为 null。`getTitleByID(0)`/`(1)` 都能查到模板 → 客户端崩；
   `getTitleByID(0xFF)` 返回 null，整块跳过。服务端 `kTalkNoTitle = 0xFF`，
   代价是聊天行不显示称号。

## 4. 原面板工具 `tools/frida_open_world_chat.py`

流程（全在 `CCDirector::drawScene` 的 GL 线程上）：

1. 用 `operator new(0x40)` + `PM_TalkDataSource` ctor 造一个数据源，挂在一个
   不可见 marker 节点（tag `CHTD`）上；重跑复用；
2. 装 thunk（见 §2）；
3. 空环时调 `onLoadingScene @0x1bf438c` 发 `cs_talk_recent_list`（0x3140）；
4. 调 `createWorldMsgPanel @0x1bf463c`，把返回的 `PM_LayerMsgPanel` 加到场景；
5. 保活一个 `0x3141` hook，把推送行交给客户端自己的 `sc_talk_recent_list`。

两个必须的补丁：

* **字符串**：客户端的 `std::string` 是单指针 COW（`data-0x18/-0x10/-0x08 =
  capacity/length/refcount`），`assign` 在 `cap == len` 时没有写结尾 0 的空间；
  `onResetWnd` 把 `data` 直接交给 `CCLabelTTF::setString`，`strlen` 会读进相邻
  堆块，纹理生成时 abort。工具把每行的三个 string 换成 `malloc` 的静态 COW 串
  （refcount = -1，客户端不会 free；故意泄漏），同时把 `+0x30/+0x44` 置 0xFF。
* **面板只放最新一行**：这个 build 里 `PM_NodeMsgUnit::create` 建**第二行**会
  SIGSEGV（GLThread，`removeAllChildren` 后 CCB 重建时野地址）。工具在
  `sanitizeDataSource` 后把 `ds+0x20` 换成一个只含 `lastObject` 的新
  `CCArray`（`createWithObject` + `retain`），再 `retain(oldPanel)` +
  `removeChild(scene, oldPanel, 0)` 泄漏旧面板（保留旧 unit，避免 CCB 析构），
  最后重建一个干净的单行面板。每次推送都走这条路径，面板显示**最新**一句。

模式：

```
~/pkq-venv/bin/python -u tools/frida_open_world_chat.py            # 开/复用
~/pkq-venv/bin/python -u tools/frida_open_world_chat.py --hold 60  # 保活 0x3141
~/pkq-venv/bin/python -u tools/frida_open_world_chat.py --fresh    # 丢旧 ds，空面板（不发 0x3140）
~/pkq-venv/bin/python -u tools/frida_open_world_chat.py --close    # 摘面板/数据源
```

`--close` 和 `--fresh` 都用 `retain + removeChild(..., 0)`，不销毁旧 unit。

## 5. 验收

* `vertical_slice`：**254 PASS / 0 FAIL ×2**。29b 断言
  `cs_talk_world` 发一行 → `0x3140` 回整环 → 第二个账号收到 n=1 的
  `0x3141`；`read_talk_row` 已按 §3 的 11 个字段更新。
* `persistence_check`：**181 PASS / 0 FAIL**。阶段 45：发一行 → `0x3141`
  回该行 → `SIGKILL` 重启 → `0x3140` 的 `count == 0` → 再发一行，环里只剩
  新行（聊天不入库）。
* 客户端：`frida_open_world_chat.py --fresh --hold 40`，另一个 headless 账号发
  `hello from the original world panel` → 服务端
  `[world] talk broadcast channel=1 rows=1` → 原面板画出头像、`chatL2demo`、
  正文和时间；截图 `artifacts/chat_panel_world_20261115.png`。再发一行
  `beta line 222` → 工具日志 `panel rebuilt`，面板只保留最新行，客户端不崩。

## 6. 遗留

* 原面板的多行渲染没有收口：第二行 `PM_NodeMsgUnit::create` 崩在 GLThread。
  这不是协议问题（环里有多行、两个 headless 客户端都能读到），是这套 CCB /
  `onResetWnd` 在这个 build 里的析构/重建问题；面板当前只显示最新一行。
* 原面板没有背景 CCB（`createWorldMsgPanel` 只建空的 `PM_LayerMsgPanel`），
  行是直接叠在主城上的；真机截图能看到行，但没有聊天框底图。
* 称号统一 0xFF，聊天行不显示称号；等 CCB 补上 `m_pTitle` 再恢复
  `family_title`（并同步 `vertical_slice` 29a 的断言）。
* 工具每重建一次面板会泄漏一个旧面板和若干静态字符串，只用于演示/取证，
  不放进产品路径。
