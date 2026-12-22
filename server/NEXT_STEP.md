# NEXT_STEP —— 实验记录（**按时间正序**，新条目追加在末尾）

> ⚠️ 这是一份**证据流水账**，用来查"为什么这样判断"。
> 入口是 `HANDOFF.md`；现状是 `HANDOFF_NEXT.md`；开机词是 `HANDOFF_PROMPT.md`。
> 本文件不是入口，也不要只读开头几节（那里是 2026-10-27 的内容），
> **新条目一律追加到文件末尾**。
> 目标始终是「补全协议数据 + 让真客户端流程跑通」，不是做可玩客户端。

---

## 当前机器状态（应该还活着，先确认）

```bash
export PATH="$HOME/android-sdk/platform-tools:$HOME/android-sdk/emulator:$PATH"
adb devices                        # emulator-5554
adb shell pidof net.crimoon.pm.quickgame
adb shell "ps -A | grep frida"     # frida-server 应为 root 运行
adb reverse --list                 # 需有 80 / 11010 / 12380 三条
pgrep -fl "pkq-server|byte_proxy"  # 服务端 12381 + 代理 12380
```

若 frida-server 没了：

```bash
nohup adb shell /data/local/tmp/frida-server > /tmp/pkq_fs.log 2>&1 &
```

若服务端/代理没了（当前推荐形态，服务端在 12381，代理在 12380）：

```bash
cd ~/pi-cwd/20261023/pkq/server
nohup ./build/pkq-server --port 12381 --http-ports 80,11010 --advertise-ip 127.0.0.1 \
      --db data/pkq.db > /tmp/pkq_srv.log 2>&1 &
nohup python3 tools/byte_proxy.py --listen 12380 --target 12381 \
      > /tmp/pkq_proxy.log 2>&1 &
```

> `mock_http.py` 已被 `pkq-server` 的 HTTP 前端取代（同端口嗅探 HTTP / 二进制帧），
> 不再需要单独跑桩。

---

## 2026-10-27 ★ 加载链打通到 70+ 命令：三个崩溃点逐个消掉

### 结论

角色创建后客户端会一口气发 70+ 条命令。桩回包不是“零值安全”：有三个 handler 会
把零字段的对象拿去解引用。逐个定位并修完后，客户端能跑完整个加载链、
`loading index 0..14` 全部就绪，进程存活 30 分钟不崩（只剩心跳）。

### 三个崩溃点（都来自 tombstone 调用链，不是猜的）

| # | 调用链 | 原因 | 处置 |
|---|---|---|---|
| 1 | `CCArray::lastObject()` ← `TK_ChatDataManager::sc_talk_recent_list+148` | 旧桩把 `u8 0 + 命令名 + 零字段` 当回包：handler 先读 `u8 type`、再读 `u16 count`，count 变成了命令名长度 `0x0012 = 18` → 循环 18 次 → 对空 CCArray 取 `lastObject()` | 桩改成**只输出零字段** |
| 2 | `ItemManager::sendTheDataToArray` ← `sc_item_equip+468` | 改成零字段时我用了 `out->WriteBytes(tmp.raw())`，而 **`WriteBytes` 会自动加 `u16` 长度前缀** → count 从 0 变 2 → 进入循环 → `getItemDataByUID` 返回 null | 改成逐字节 `WriteU8` |
| 3 | `TK_MailsOperator::sort()` ← `insertHist` ← `sc_hist_get_list+0xa8` | 邮件对象字段全零，排序时解引用 | **不回包**（新增 `World::ShouldAnswer()` 丢弃名单）|

### 字节级验证（修 #2 前后的同一条命令）

```
修前 0x2ced 回包: 00 00 00 0d | 00 | 2c ee | 00 04 00 00 00 00    ← 多了 00 04 长度前缀
修后 0x2ced 回包: 00 00 00 0b | 00 | 2c ee | 00 00 00 00          ← 4 字节字段，正确对齐
```

### 修完后的实际进度

加载链最后一条是 `0x4dbd`（约 70 条全部应答成功），之后只剩 10s 一次的心跳：

```
cs_role_info / cs_ger_info / cs_item_bag / cs_item_equip / cs_ger_pos_list /
cs_daily_get_list / cs_message_notice / cs_message_notice2 / cs_mail_unread_num /
cs_activity_get_list / cs_hron_open_time / cs_hula_open_time / cs_nanm_open_time /
cs_huarong_info / … / 0x3a9c / … / 0x4dbd
```

客户端日志：`loading index 0..14` 逐个就绪，此后 `PM_TimerManager` 每 3 分钟刷一次。

### 卡在哪

`loading index 14` 之后再无动静。目前唯一被静默丢弃的命令是 `0x2ced`，下一个怀疑对象。
`sc_hist_get_list` 的真实布局已读到：`u8 类型(1..5，否则走断言)` + `u8 是否清空` +
`u16 条数` + 每条交给 `insertHist` → 空列表回 `01 00 00 00` 即可（type 不能回 0）。

### 踩到的两个环境坑

- 模拟器屏幕超时：黑屏后 `input tap` 不进入游戏，看起来像“点击坐标错了”。
  先 `adb shell settings put system screen_off_timeout 1800000`。
- `adb root` / 模拟器重启会重启 adbd，`adb reverse` 全丢，必须重新映射 80/11010/12380。

### 本轮改的文件

| 文件 | 改动 |
|---|---|
| `src/world.cpp` | 桩回包改成纯零字段；新增 `World::ShouldAnswer()` + 丢弃名单（`0x2ced`）|
| `include/pkq/world.hpp` | `Submit(..., bool* reply)`、`Request::reply`、`ShouldAnswer` 声明 |
| `src/main.cpp` | 不回包时打印 `-> (no reply)` 并继续读下一帧 |

---

## 2026-10-26 ★★ 卡点破了：服务端 → 客户端是另一种帧头

### 结论（一句话）

客户端**发请求**用 `[u16 BE 总长][u8 flag][u16 BE cmd]`，
但**收响应**用 `[u32 BE 总长][u8 kind][u16 BE cmd]`。以前一直按发送侧布局回包，
所以每个回包都被读成一个几十万字节的长度，帧永远进不了分发器。

### 字节级证据（`objdump -d`，`libgame.so`）

`SocketClient` recv 线程体 `0x112ac98` 每轮调 `0x112a744` 读一帧：

```
112a7b4: recv(fd, buf, 4, 0)                     ; 先读 4 字节
112a8b4: w1 = (b1<<16) + (b0<<24)                ; 拼 u32 BE
112a8bc: w1 += (b2<<8); w26 = w1 + b3            ; w26 = 总长
112a8dc: cmp w26, w22(=4); if <= -> 空 body
112a8e4: w2 = w26 - 4                            ; 还要读多少
112a900: recv(fd, buf, min(w2,1024), 0)           ; 分块读完
112a96c: b = body[0]; if (b == 1) -> 0x112abc0   ; kind 1 = zlib
112a984: w20 = (body[1]<<8) | body[2]            ; cmd
112a9a8: CCLog("proto rev %d", w20)             ; ← 这行日志来自 recv 线程
112a9b4: new CCObject(0x40)                      ; SocketResponse
112aa00: strh w20, [obj+0x20]                    ; proto 字段
112aa84: SerBuffer::Write(body, len)             ; 包一层 [u16 len] 前缀
```

`SerBuffer::Write(void*,u32)` @ `0x11288e8` 先 `strh SwapInt16(len)` 再 `memcpy`，
所以 handler 看到的是 `[u16 len][kind][cmd][payload]`，这也解释了为什么
`SocketHeartBit::onServerMsgRecv`（`0x112b5a8`）开头是
`SkipUINT16 → SkipUINT8 → ReadUINT16(cmd)`。

### 旧日志里的那个数字早就是答案

之前一直出现的 `error get 327719`：`327719 = 0x00050027`，正是**心跳回包**
`00 05 00 27 1e` 的前 4 字节按 u32 读出来的值。当时把它当"未知错误码"，
实际上是"我以为这帧有 327719 字节"。

### 改完立刻通了（`tools/byte_proxy.py` 逐字节）

```
#3 C->S  17B  00 0c 00 30 0d 00 05 "9.7.1" | 00 05 00 27 1d
#3 S->C  10B  00 00 00 0a 00 30 0e 01 00 32          ← 新帧头
#3 C->S 158B  00 9e 00 27 11 ...                     ← 客户端终于发登录了
#3 S->C  94B  00 00 00 5e 00 27 12 ...               ← sc_account_login
```

### 同时修掉的另外两个问题

1. **心跳回包必须带 `u32 服务器时间`**：`SocketHeartBit::onServerMsgRecv` 在
   `0x112b6bc` 读 `UINT32`，为 0 打 `server time < 0: 0`，心跳计数不清零，
   最终弹「服务器断开,请重新连接」。之前"回空载荷"的结论作废。
2. **`byte_proxy.py` 的 5 秒超时**：`socket.create_connection(..., timeout=5)` 的
   超时会跟着 socket 走，空闲 >5 秒就 `timed out` → 关读半边 → 客户端看到 EOF。
   心跳间隔正好 10 秒，等于每次心跳前都把连接砍了。改 `settimeout(None)` 后
   会话可以一直活着（实测 10 分钟+）。

### 解锁的新链路（全部来自真客户端点击）

```
cs_version(12301)          -> u8 1 + u16 50
cs_account_login(10001)    -> 158B 请求 / 94B 回包 -> 客户端进 TK_SceneRoleCreate
cs_rolename_check(10016)   -> u8 1 -> 客户端自动发 cs_account_create
cs_account_create(10003)   -> u8 1 -> 客户端自动发 cs_trSpecial_select
cs_trSpecial_select(15203) -> 桩 -> 客户端显示 4 只初始精灵（本地表渲染）
cs_role_info(10101)        -> 62 字段快照（客户端接受）
cs_role_select_ger(10182)  -> 请求 u16 type_id(5020)，回 u8 1 -> 进加载
```

### 新的卡点：加载链回包布局不对 → SIGSEGV

进加载场景后客户端一秒内发 ~40 条命令，随后崩溃（推断是桩里的命令名字节被当成字段解析）：

```
Fatal signal 11 (SIGSEGV), code 1 (SEGV_MAPERR), fault addr 0x18 in tid (GLThread)
proto rev 13351 / 13380 / 13375 之后崩
```

涉及命令（顺序即日志顺序）：`0x3a9c`、`0x28cf`、`0x4fb1`、`0x3426`、`0x3443`、
`0x343e`、13350、13374、13379、`0x3b61`、`0x27b1` ……
下一位就从这里开始，用 `protocol.yaml` 的 `response_fields` + 对应 `sc_*` 反编译补真回包。

### 本轮改的文件

| 文件 | 改动 |
|---|---|
| `src/frame.cpp` / `include/pkq/frame.hpp` | 新增 `EncodeResponseFrame()`（u32 总长 + kind + cmd）+ 自检断言 |
| `src/main.cpp` | 回包默认用新帧；`PKQ_REPLY_FRAME=legacy` 保留旧行为 |
| `src/world.cpp` | 心跳回 `u32 时间`；新增 `OnRoleNameCheck` / `OnAccountCreate` / `OnRoleSelectGer` |
| `include/pkq/domain.hpp` | `SessionState::pending_role_name`（建号名字在 rolename_check 里选的）|
| `tools/byte_proxy.py` | 不再 5 秒超时；打印 EOF/错误方向；hexdump 放宽到 200B |
| `tools/vertical_slice.py` / `tools/test_client.py` | 兼容两种帧头；`cs_version` 断言改成真实契约 |
| `tools/frida_forge_once.py` | 无需改动 |

---

## 2026-10-25 12:10 更新：真客户端已经说二进制协议了 ★

这一轮越过了「客户端不连接」的墙，并**用真客户端验证了逆向出来的帧格式**。

### 关键突破：地址补丁

`tools/patch_so.py`（新增）把服地址直接钉进 `libgame.so`，不需要 frida：

```
getServerIP / getServerIP6   -> adrp/add/ret 指向 "127.0.0.1"
getServerPort / getServerPort6 -> movz w0, #12380; ret
```

字符串写在改短 URL 留下的 NUL 空洞里（`0x237004a`）。补丁后客户端**真的连上**
`:12380` 并发帧，服务端日志：

```
[net] session 1 open from 127.0.0.1
[net] session 1 cmd=0x300d in=7B -> out=9B     ← cs_version（手写真实现，被接受）
[net] session 1 cmd=0x271d in=0B -> out=19B    ← cs_account_heart（当时还是桩）
```

**这是全项目最关键的一次验证**：`[u16 BE len][u8 flag][u16 BE cmd]` 的帧格式、
`cmd+1` 的应答约定，都在真客户端上跑通了。

### 实测得到的三个必要修正

| 问题 | 现象 | 修正 |
|---|---|---|
| `/update_new` 回包缺 `type` | 客户端崩在 `onVersionHttpMsgRecv+284`（`atoi(nullptr)`） | 回包必须含 `"type":"0"`（已加 `BuildVersionReply()`） |
| `cs_account_heart`(0x271d) 用生成桩 | 客户端 `error get ...` 刷屏 | 改成真实现：只回 `u8 0` |
| `server_list` 记录字段数不对 | 客户端日志「**列表ip 数据错误**」 | 解析器读 `status→display→id→port→**ip**`，每步都要求后跟逗号 → 记录是 **5 个字段，IP 是最后那个字符串** |

`parseServerList2` 里判定「列表ip 数据错误」的位置：`0x1e5d9a8`（读完
`atoi → struct+0x8` 之后 `cmn w0,#0x1` 跳 `0x1e5ddc0`）。

现在 `--advertise-ip` 控制写进 `server_list` 的 IP，默认 `127.0.0.1`：

```
server_list = "0,1,1,<port>,<ip>"
```

### 服务端本轮新增能力

```bash
./build/pkq-server --port 12380 --http-ports 80,11010 --advertise-ip 127.0.0.1
```

- 同一端口（12380）先答 HTTP 登录，再走二进制帧（首字节嗅探区分）
- 80 / 11010 作为纯 HTTP 口（资源 CDN、账号服务）
- 账号/ticket 与二进制会话共用 SQLite 同一条记录
- 每条命令都打印 `cmd / in / out` 字节数，便于对拍

### 13:20 更新：全链路已验证通过 ✅

按上面的修正重跑（模拟器重启后），客户端表现：

```
界面：1区 | 1 | 新                 ← server_list 5 字段 + status=2 生效
日志：Client connect OK ！ IP: 127.0.0.1:12380
      socket is connect : 1
      socket recieve succeed!
客户端 proto 日志：
      proto sent 12301, expect rev 12302     ← cs_version   (0x300D / 0x300E)
      proto sent 10013, expect rev 10014     ← cs_account_heart (0x271D / 0x271E)
```

服务端统计：`cmd=0x300d`（2 次）、`cmd=0x271d`（44 次），全部应答成功。

**这验证了三件事**：
1. `server_list` 记录 = `status,display,id,port,ip`（5 字段）；
2. 帧格式 `[u16 BE len][u8 flag][u16 BE cmd]` 与 `cmd+1` 应答约定，在真客户端上成立；
3. `cs_version` / `cs_account_heart` 两条命令的响应格式正确。

### 状态字段语义（实测）

| 值 | 界面显示 |
|---|---|
| 0 | 爆满 |
| 1 | 维护 |
| **2** | **新（正常）** |

### 17:05 更新：心跳回包必须为空

`protocol.yaml` 里 `cs_account_heart` 的 `response_fields: []` —— 实测证明**回空载荷才对**。
之前回 `u8 0` 会让客户端刷 `No Heart Bit Recive:N` 并反复重连；改成空载荷后：

```
[net] cmd=0x271d in=0B -> out=0B     ← 每 10 秒一次，稳定，不再重连
```

界面稳定在 `1区 | 1 | 新`，服务端日志干净。

### 19:35 更新：帧格式逐字节对齐，但版本回包没被分发

用 `PKQ_DUMP=1` 打印原始字节，客户端请求与服务端回包对比：

```
客户端 cs_version : 00 0c | 00 | 30 0d | 00 05 "9.7.1"     len=12 = 5 + 7 ✓
服务端回包        : 00 08 | 00 | 30 0e | 01 00 32          len=8  = 5 + 3 ✓
客户端心跳        : 00 05 | 00 | 27 1d                     len=5  = 5 + 0 ✓
服务端心跳回包    : 00 05 | 00 | 27 1e                     ✓ 客户端接受
```

**帧格式完全一致**（长度含自身 2 字节、flag=0、cmd 与 `cmd+1`）——心跳链路已证明。

`12302` 的处理逻辑也挖到了（`onServerMsgRecv` @ `0x1d07f3c`）：

```
ReadUINT8(result)
  result == 1 -> TK_LayerFirstLogin::cs_account_login()   ← 我们需要的分支
  result == 2 -> 显示更新弹窗
  其他        -> 注销 12302 处理器后返回
```

已把回包改成 `u8 1 + u16 50`。**但客户端仍然不调 `cs_account_login`**，
而且钩 `onServerMsgRecv` / `testResponse` / `dispatchResponseCallbacks` **全都没触发** ——
说明这个回包根本没进分发器（心跳却能进）。

会话时序显示：session 1 收到 `cs_version` → 我们回包 → 客户端又发了 4 次心跳
（约 40 秒）→ 才重连。回包是在活连接上发出的，所以不是"写到死连接"。

### 23:00 更新：★★ 根因锁定 —— 注册被 `isAlive()` 门控

`12302` 的处理器是在 **`TK_LayerFirstLogin::cs_version()`** 里注册的，
但那段代码被 `SocketClient::isAlive()` 门控：

```
1d0689c: bl  isAlive
1d068a4: cbnz w0, 0x1d06a18      ; socket 已连接 -> 跳过注册，直接走发送
...
1d068c0: getInstance
1d068d8: bl  registerResponseObject(12302, onServerMsgRecv, this)   ; 仅在未连接时执行
1d068dc: setServerIP(...)        ; 服务器地址也是在这里设置的
1d068e8: setServerPort(...)
```

**这解释了全部现象**：
- 我们的流程里，HTTP 登录回包后客户端立刻建立 socket 并开始心跳；
- 等玩家点「进入游戏」时 socket 已 alive → 走 `0x1d06a18` 分支，**处理器不注册**；
- 于是版本回包到达时注册表里没有 12302，`testResponse` 查不到回调，静默丢弃
  （`proto rev` 日志从不出现）；
- 心跳不受影响，因为 `SocketHeartBit` 每条心跳都会自己注册 10014。

真实流程是「**未连接时**点进入游戏 → 注册 12302 → 设置 IP/端口 → 连接 → 发版本」。

### 23:00 状态：注册问题已修好，分发仍未打通

`tools/patch_so.py` 现在会把 `cs_version()` 里**三处** `isAlive()` 守卫
（`0x1d068a4 / 0x1d068b0 / 0x1d068bc`）改成 `nop`，强制每次都走
「注册 12302 + setServerIP/Port」分支。

补丁后客户端日志里 **`The proto (12302) doesn't exist, unregist fail` 消失**
—— 证明注册确实发生了。但回包仍未进分发器（`proto rev 12302` 依旧不出现）。

已排除的额外变量：
- 回包 flag 改成 1（`PKQ_REPLY_FLAG=1`）→ 无效
- 回包载荷换成空 / `u8 1 + u16 50` → 都无效
- 回包延迟 0 / 2.5s / 9s → 都无效

### 23:15 更新：收包侧的切帧字节序和发送侧不同（强假设）

读 `0x112a960`–`0x112a9a8` 这段（recv 线程体内）：

```
112a96c: ldrb w2, [x0]          ; byte0
112a970: cmp  w2, #0x1
112a974: b.eq 0x112abc0         ; byte0 == 1 -> 另一条分支
112a984: ldrb w20, [x0, #1]     ; byte1
112a988: ldrb w0,  [x0, #2]     ; byte2
112a98c: lsl  w20, w20, #8
112a990: add  w20, w20, w0
112a994: uxth w20, w20          ; len = (byte1 << 8) | byte2
112a9a8: CCLog(...)             ; 打印这个长度
112aa00: strh w20, [x19, #0x20] ; 作为 SocketResponse 的长度字段
```

也就是**收包侧把长度读在 byte1..2**，并且 **byte0 是"种类"字节（==1 走另一条路）**；
而我们发送用的是 `[u16 len][u8 flag][u16 cmd]`（长度在 byte0..1）。

这正好解释：客户端能解析它自己发出的帧（那是 send 侧的另一套拼装），
但**收不了我们的回包** —— 它按 `len=(byte1<<8)|byte2` 算长度，
我们回包 `00 08 00 30 0e ...` 会被算成 `len=0x0800`，于是丢帧。

**验证结果：假设不成立**。加了 `PKQ_FRAME_KIND=1` 按
`[u8 kind][u16 len][u16 cmd]` 编码回包，客户端仍然不打 `proto rev` / `version result`。

也就是说我读到的那段 `0x112a96c` 解析（`len=(byte1<<8)|byte2`）**不是**这条 TCP 链路
的切帧路径（更可能是另一个 transport / "6" 变体），真正的切帧还在别处。

### 23:30 更新：底到 `recv/read` 层，仍看不到我们的帧

同时 hook 了 libc 的 `recv` / `read` / `recvfrom` / `readv`，并把每次读到的
字节打出来。结果：

- 唯一一次 `recv` 是 **302B 的 `HTTP/1.1 200 OK`**（libcurl 的 HTTP 层）；
- 其余 `read`/`recvfrom` 的调用者都在别的模块里（`+0x836c2da8`、`+0x36cbcbb08` …）；
- **没有任何一次读到我们发的二进制帧**（`00 05 00 27 1e` / `00 08 00 30 0e …`）。

也就是说：客户端那次 `socket recieve succeed!` 并不是"收到了我们的帧"，
游戏 socket 的收包路径**不在这些 libc 入口上**（可能走 `syscall` 直调，
或在另一层封装里）。

### 已经排除的全部变量（不要再试）

| 变量 | 取值 | 结果 |
|---|---|---|
| 回包载荷 | 空 / `u8 1` / `u8 1 + u16 50` | ✗ |
| 回包 flag | 0 / 1 | ✗ |
| 回包延迟 | 0 / 2.5s / 9s | ✗ |
| 帧头字节序 | `[u16 len][u8 flag]` / `[u8 kind][u16 len]` | ✗ |
| 12302 注册 | 三处 `isAlive` 守卫已 NOP | ✓ 注册成功，但回包仍不分发 |

所以最后一块在**收包线程切帧**：`SocketClient` 的 recv 线程体在
`0x112a268 + 0x92c ≈ 0x112ab94` 附近（代码被 Ghidra 并入 `getInstance` 的
函数体），它按 `byte0..byte3` 读长度/flag/cmd 后决定是否调用
`testResponse`。下一步就是把这 200 行读完，确认它接受的帧边界条件。

### 修法（两条，第一条已实现）

1. **时序**：让「进入游戏」的点击发生在 socket 建立之前 —— HTTP 登录回包一出现就点
   （需要毫秒级编排，本机模拟器抖动大，还没卡准）；
2. **补丁**（更稳）：把 `0x1d068a4` 的 `cbnz w0, 0x1d06a18` 改成不跳，
   强制每次都走「注册 + 设置地址」分支。这是 4 字节补丁，比抢时序可靠得多。

---

### 20:55 更新：真正的原因 —— 客户端在发版本请求前就注销了 12302 处理器

把 `CCLog` 全量打印（不过滤），客户端在连接建立瞬间说：

```
The proto (10002) doesn't exist, unregist fail.
The proto (12302) doesn't exist, unregist fail.     ← 我们的回包没有处理器可接
The proto (15202) doesn't exist, unregist fail.
>>> proto sent 12301, expect rev 12302
```

也就是说：**发 `cs_version` 时 `12302` 的处理器并不存在**，所以我们的回包在
`SocketClient::testResponse` 里查不到回调，被静默丢弃（`proto rev` 那行日志从不出现）。

这也解释了为什么：
- 心跳能工作（客户端每次重连都会重新 `already registed proto:10014`）；
- 版本回包永远无效（handler 在别处、更晚才注册）。

`testResponse` 的伪代码（REA 反编译确认）就是"按 proto 查注册表 → 查不到就什么都不做"：

```c
CCLog("proto rev %d", proto);
find(this+0x28, proto);
if (found && callbacks.count) { ...invoke callbacks... }
```

### 结论：不是回包格式问题，是**时序/场景**问题

真实流程里 `cs_version` 的交换发生在**登录层（TK_LayerFirstLogin）还活着**的时候；
我们伪造登录后客户端直接跳到 `TK_SceneServerList`，登录层已销毁，
`12302` 的处理器随之消失，于是回包无人接收。

**下一步**：让版本交换发生在登录层存活期间 ——
要么把伪造登录的时机推到连接之后（先连、再伪造），
要么找到注册 12302 的那段代码（`frida_proto_map` 已经能在某些时机抓到它），
看它是谁、在什么条件下注册。

---

### 19:57 更新：延迟回包无效

加了 `PKQ_REPLY_DELAY_MS`（回包前 sleep），试了 2500ms —— **仍然没用**：
客户端只有一个 `proto sent 12301`，从不打 `version result`，也不发登录。

所以不是"注册晚于回包"的竞态。

**下一步**（按成本排序）：
1. **把 `SocketClient::testResponse`（`0x112b838`, 0x374 字节）读完** —— 它是回包进入
   分发器前的唯一校验点，里面必然有"长度/命令/标志"的判定条件；这是最确定的路；
2. 试"回包 cmd 用 12301（回显请求 id）"；
3. 试"回包 flag 回显请求的 flag（0x00）"（目前也是 0，但要确认客户端是否按 flag 分流）。

另外可以顺带确认：客户端收到我们的帧后，`socket recieve succeed!` 有打印，
但 `dispatchResponseCallbacks` 钩子不触发 —— 说明帧在 **recv 线程里就被丢弃**，
甚至没进响应队列。这也是为什么 `testResponse` 的钩子同样没触发。

---

### 18:45 更新：拿到了客户端的 proto→handler 表（新工具）

`tools/frida_proto_map.py`：hook `SocketClient::registerResponseObject`
(`0x112bcec`, 签名 `(int proto, member-fn, CCObject*)`），运行时 dump 出客户端
**自己注册的完整协议表**。挂上后点了两次进游戏，收到 89 条：

```
10014 (0x271E) -> +0x112b5a8    心跳回包
12302 (0x300E) -> +0x1d07d04    版本回包  ← 目标
10102..10160   -> +0x1e3bbd8    一批共享处理器
```

**12302 的处理器是 `TK_LayerFirstLogin::onServerMsgRecv`**，它内部会调
`TK_LayerFirstLogin::cs_account_login()` —— 也就是我们一直等的登录请求。

它的读取顺序（`0x1d07d48` 起）：

```
SkipUINT16   ← 跳过帧头长度
SkipUINT8    ← 跳过帧头 flag
ReadUINT16   → 读回 cmd（12302），据此分发
ReadUINT8    → payload 第一个字节 = result；**为 0 直接走错误分支**
```

所以版本回包 = `u8 result(≠0)` + 其余字段。已按此改为 `u8 1 + u16 50`（3B）。

改完后客户端稳定：`proto sent 12301 → rev 12302` ✓、心跳正常，**但仍不发
`cs_account_login`**。说明 12302 分支里还有其他判定（版本号比较？），
需要把 result 字节之后的逻辑读完。

### 之前的卡点

客户端连上、版本、心跳都通了，但**始终不发 `cs_account_login`（0x2711）**，
而且持续一段时间后会开始刷 `error get 327719` 并重连。可能原因：

1. `cs_version` 的回包布局不对（我们现在是 `u8 0 + u16 1 + u16 1 + u32 50` = 9B），
   客户端可能只取了其中一部分就停止推进；
2. 客户端在等服务端**主动下发**某个握手包（`sc_*`）才开始登录；
3. 需要 UI 上真正的「选服」动作（点服务器条目）而不仅是按钮。

### 下一步（很小的增量）

1. 客户端反复打 `No Heart Bit Recive:N` 并重连 —— 说明它**还期望服务端主动发心跳**。
   在 World 的 tick 里给在线会话定时推一帧心跳即可；
2. 之后应能看到 `cs_account_login`（0x2711 = 10001）；现在还没触发，
   可能是被「未收到服务端心跳」挡住，也可能要额外的 UI 动作。

---

## 2026-10-25 09:55 更新：服地址到底存在哪（已定位到字节级）

### `/select` 的回包是被忽略的

`http_cs_server_info`（`0x1d06430`）在 `send` 之前把请求的回调字段清空：

```
1d0660c: str xzr, [x19, #0x48]     ; target   = null
1d06614: str xzr, [x19, #0x50]     ; selector = null
```

所以**无论 `/select` 返回什么，客户端都不会解析**。之前一直往它身上找是不对的。

### 服地址的真正存储（全局，非实例成员）

`SocketClient` 的地址放在基址 `0x2c45020` 的全局块里：

| 全局偏移 | 绝对地址 | 类型 | 写入者 |
|---|---|---|---|
| +0x80 | `0x2c450a0` | `std::string` | `setServerIP` (`0x1129e34`) |
| +0x88 | `0x2c450a8` | `std::string` | `setServerIP6` (`0x1129e74`) |
| +0x94 | `0x2c450b4` | `int` | 重连循环按 `ldr w1,[x21,#0x94]` 读 |
| +0xb0 | `0x2c450d0` | `int` | `setServerPort` (`0x1129eb4`) |

重连循环在 `0x112a33c ~ 0x112a390`：`sleep(1)` → 直接读 `[x21,#0x88]` 打日志
（所以日志永远显示空）→ 再调 `getServerIP6()` / `getServerPort6()` 去连。

### 真正设置 IP 的两个调用点（关键）

抓 `CCLog("SocketClient::setServerIP:%s")` 的调用者，只有两处：

```
caller = +0x1d05250   → 在 TK_LayerFirstLogin::onGuestHttpMsgRecv (0x1d050ec) 里
caller = +0x1d068e4   → http_cs_server_info 之后的另一个函数
```

**`onGuestHttpMsgRecv` 会设置 IP** —— 说明「游客登录」那条路（`guest?macaddr=`）
才是带服地址的分支。这才是下一步该挖的地方，而不是 `/select`。

### 系统调用级证据（09:58）

在 libc `connect()` 上挂钩，实测客户端这一轮只发起了三个 IPv4 连接：

```
connect -> 127.0.0.1:12380   x2     ← 登录 + /select 两个 HTTP
connect -> 127.0.0.1:11010   x1     ← /update_new
connect -> 120.27.88.205:80  x1     ← 光环/字节 SDK 的外部上报
```

**没有任何一次是二进制协议连接** —— 说明重连循环在地址为空时直接跳过，没走到 connect。
即使把 `getServerIP6()/getServerPort6()` 的返回值替换成 `127.0.0.1:12380`
（`retval.replace`）也一样，所以那个循环的地址很可能在**线程启动时**就取好放进了局部变量。

### 下一步（二选一）

1. **重连循环入口**：hook `0x112a2d0` 附近（`sleep(1)` 之前）拿到线程栈帧，直接改它的局部变量；
   或者干脆在 frida 里自己起一个线程调 `SocketClient::Send(SocketRequest*)`，
   喂一个手搓的登录帧，看服务端是否回应 —— 这条能绕开 iOS/网络层的坑；
2. **换杠杆**：真机联调的价值已挖到收益递减点（协议静态已 81.5%，
   剩下的变长战斗报文本来就要抓包）。可以转去把服务端按已确认的契约补完
   （`server_list`、`select` 都是明牌了）。

### 试过但不生效的手段（别再试）

- 直接写 `0x2c450a8` 为指针 / 写 SSO std::string → 日志仍空
- 400ms 定时调用 4 个 setter → 有效但随后被客户端自己覆盖
- `Interceptor.attach(...onLeave){ retval.replace(...) }` 覆盖
  `getServerIP`/`getServerIP6`/`getServerPort`/`getServerPort6` → 仍不连

---

## 2026-10-25 09:00 更新：客户端已经进入「每秒重连」状态，只差服地址

链路现在稳定走到：

```
received server list response! → ServerList::initList
→ 登录界面渲染出我们的服务器（0,1,1,12380 → 显示「1区 / 1 / 正常」）
→ 点「进入游戏」→ GET /select?accid=0&serverID=1
→ socket send thread start!
→ 每秒打一次 connect ip:   ← 地址是空的，所以在原地重试
```

`/select` 的发送者是 **`TK_LayerFirstLogin::http_cs_server_info(int)`（`0x1d06430`）**，
发送点 `0x1d06660`（用 hook `CCHttpClient::send` 抓 return address 定位到的）。

### 已确认的接口清单

| 接口 | 端口 | 触发时机 |
|---|---|---|
| `GET /&devid=<uni>&version=<ver>&qdevid=<devid>` | 12380 | 登录回调 |
| `GET /update_new?name=<pkg>&projectID=0` | 11010 | 进登录界面 |
| **`GET /select?accid=<accid>&serverID=<id>`** | 12380 | 点「进入游戏」 |

### 卡点：`/select` 回包里的服地址

试过把 `ip/port/serverip/serverport/serverIP/serverPort/addr/address/host` 全塞进回包
（232 字节），客户端仍然 `connect ip:`（空）。也试过：

- 用 frida 改写 `setServerIP/setServerPort` 的寄存器参数 → **不生效**
- 在 setter `onLeave` 里回调真实 API → 只对早期调用有效
- 每 400ms 定时给 4 个 setter（含 `setServerIP6/setServerPort6`）写回 `127.0.0.1:12380`
  → `connect ip:` 依旧为空（说明重连线程读的不是这几个 setter 写的字段/实例）

**下一步**：反编译 `http_cs_server_info`（`0x1d06430`）后半段（`0x1d06580`~`0x1d066a0`），
看它在 send 之前把回包里的哪个字段写进哪个偏移；或者直接 hook `connect ip:` 那行日志
所在的函数，读它取 IP 的来源偏移。

---

## 2026-10-25 08:25 更新：登录界面已经能显示我们造的服务器，并走到了 /select

### 完整可用回包（实测界面已渲染）

```json
{"result":0,"accid":"a","uid":"a","valid_time":1,
 "server_list":"0,1,1,12380","login_history":"","age":0,"login_ticket":"t"}
```

`server_list` 每 4 个字段一台服，实测语义（看界面 + 日志反推）：

| 字段 | 含义 | 证据 |
|---|---|---|
| f0 | 状态：0=正常，1=维护 | `1,1,1,1` 显示"维护"；`0,1,1,12380` 可进 |
| f1 | 显示用的数字列 | 界面第二列 |
| f2 | 服名（`N区`） | `127.0.0.1` → 界面显示"127区" |
| f3 | 端口 | 待确认 |

`login_history` 必须留空（非空会让 `parseLatestServerIDs2` 返回非 0 并中断
`initList`）。`server %s` 打印的是 `login_history` 而不是服名。

### 新发现的接口（客户端真正往前走之后才暴露）

```
GET /select?accid=<accid>&serverID=<id>        ← 点「进入游戏」后发出
GET /update_new?name=<pkg>&projectID=0         ← 进登录界面时发出
```

答完 `/select` 之后客户端会打印 **`socket send thread start!`**，即已经启动二进制协议
发送线程；但紧接着：

```
SocketClient::setServerIP:      (空)
SocketClient::setServerPort:0
```

说明 **`/select` 的回包里应该带游戏服 ip/port**（我们给的 `{"result":0,"ip":...}` 没被采用）。
把 `/select` 的解析函数挖出来就已到终点。

### 没work的小技巧（别再试）

- frida 里改 `this.context.x1` 覆盖 `setServerIP/setServerPort` 参数：**不生效**
  （函数体内重新取参）。
- 在 setter 的 `onLeave` 里再调一次真实 API：只对早期调用生效，`/select` 之后的
  赋值不经过这两个函数。
- 连续多次 forge：客户端会 destroy 单例然后崩，**每轮只能 forge 一次**。

---

## 2026-10-25 01:45 更新：客户端已经能解析我们的回包并进 TK_SceneServerList

### 决定性前提（之前所有失败的总原因）

QuickSDK 的 `LoginActivity` 盖在游戏前面时，cocos 主循环是**暂停**的，而
`CCHttpClient::dispatchResponseCallbacks` 由主循环驱动 —— 所以回包永远不派发。
**把 `com.crimoon.common.ProjectTK` 拉回前台**（在 forge 之后）就通了：

```
forge → onHttpMsgRecv(0.5s) → received server list response! → PARSE_BLOCK
      → ServerList::initList → server %s → socket is new → go to : TK_SceneServerList!
      → onLoginSuccess → couldn't connect to the account server.（因为 serverIP 还是空）
```

### 回包 JSON 的确切 key（静态确认，`initList` @0x1e5e9fc）

| key | 含义 |
|---|---|
| `result` | `asInt()`，成败 |
| `accid` / `uid` / `valid_time` | 账号信息 |
| **`server_list`** | 服务器列表，**字符串**，逗号分隔，**每 4 个字段一台** |
| `login_history` | 上次登录记录（`parseLatestServerIDs2`）|
| `age` | `asInt()` |
| `login_ticket` | 登录票据 |

`server_list` 的 4 个字段在 `parseServerList2`（`0x1e5d670`）里的落点：

```
field0 -> atoi -> struct+0x18
field1 -> atoi -> struct+0x1c
field2 -> std::string（IP 或名字）
field3 -> atoi -> struct+0x8
```

实测 `"1,S1,127.0.0.1,12380"` 时日志出现 `serverID:%d <- 127`、`server %s` 为空、
`setServerIP` 空 —— 说明字段顺序/含义还没对上（大概率 field1 是显示名、
field2 才是 IP，或前两个 int 的顺序相反）。

### 02:05 更新：槽位映射实测出来了

用一个「全是不同数字」的 `server_list`（`"1000,2000,3000,4000"`）一次定位槽位，
客户端日志给出：

```
serverID:3000        ← id 来自 index 2
SocketClient::setServerIP:   (空)
SocketClient::setServerPort:0
```

结合 `parseServerList2` 的写回偏移（f0→+0x18, f1→+0x1c, f2→string, f3→+0x8）：

| 索引 | 落点 | 实测证据 |
|---|---|---|
| 0 | int +0x18 | — |
| 1 | int +0x1c | — |
| **2** | **id**（`serverID:%d` 打出 3000） | ✅ |
| 3 | int +0x8 | 端口仍是 0，说明不在 3 |

`login_history` 必须留空 —— 非空时 `parseLatestServerIDs2` 返回非 0，
`initList` 里那条 `cbnz w0, 0x1e5ec74` 会直接中断整条链。

**注意**：`server %s` 打印的是 `login_history` 的值，不是服务器名（之前被它误导）。

### 下一步（很小了）

1. **反编译 `setSelectInfo`（`0x1e5e950`）**，确认「当前服」是按什么挑的
   （哪个字段、和 `age` / `login_history` 怎么配合）。现在 `serverID` 有值但
   IP/端口为空，说明**没匹配到任何一台服**；
2. 试 `"ip,port,id,?"` 类排列（ip 是 `std::string`，落在 index 2 之后的写回点）；
3. serverIP/Port 一旦非空，`couldn't connect` 消失，客户端就会连 `:12380` 走二进制协议。

### 快速迭代工具

```bash
adb shell am start -n net.crimoon.pm.quickgame/com.crimoon.common.SplashActivity
sleep 32; adb shell input tap 562 1917      # 进入游戏
/tmp/pkq-venv/bin/python tools/frida_forge_once.py --refire 0 --settle 20
grep -aE 'seq\[|GAME|CHECK' /tmp/pkq_http.log | tail -8
```

`frida_forge_once.py` 会 attach → forge（纯 native 调 `TK_SDKManager::login`）→
把游戏 Activity 拉回前台 → 打印客户端自己的 `CCLog` 链路。

---

## 2026-10-24 23:50 更新：找到一个污染了所有早期结论的桩 bug

**`tools/mock_http.py` 的 sequence 分支忘了给 `status` 赋值**，发响应时抛
`NameError`，处理线程直接死掉 —— 客户端**什么都没收到**，libcurl 干等 60 秒超时
（实测 `getinfo` 返回 28 = CURLE_OPERATION_TIMEDOUT）。已修（分支里补 `status = "200 OK"`）。

影响：**之前所有"回包 200 已送达、客户端无反应"的结论都不可信**，需要重跑。
桩现在已被独立验证，原始 socket 抓到的响应是合法 HTTP：

```
HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 76\r\n
Connection: close\r\n\r\n{"result":0,"accid":...,"uid":...,"valid_time":...}
```

### 新的时序事实

| 观测 | 值 |
|---|---|
| `TK_SDKManager::login` → 请求真正到达服务端 | **约 40 秒**（`onLoginWithPath` 立即执行，TCP 却晚 38~42s） |
| 单次传输超时 | **60 秒**（libcurl `CURLOPT_TIMEOUT`） |
| HTTP 实现 | **libcurl**（`processGetTask` 调 `configureCURL`，符号被剥成 `stopEffectJNIj+0x...`） |
| 观察窗口要求 | 至少 **100 秒**，否则必然漏掉回调 |

### 00:40 更新：反编译坐实了 HTTP 层，但发现请求不是它发的

REA 反编译 `processGetTask`（`0x1f0af24`）得到 libcurl 的真实入口：

| 函数 | 地址 | 说明 |
|---|---|---|
| `curl_easy_init` | `0x2010080` | |
| `configureCURL` | `0x1f0aeac` | 设 `CURLOPT_PROXY`(10010)、`TIMEOUT`(13)、`CONNECTTIMEOUT`(78) |
| `curl_easy_setopt` | `0x2011128` | `URL`=10002，`WRITEFUNCTION`=20011，`WRITEDATA`=10001 |
| **`curl_easy_perform`** | **`0x20011bc`** | 返回 CURLcode；之前观测到 **28 = 超时** |
| `curl_easy_getinfo` | `0x2010490` | `CURLINFO_RESPONSE_CODE`=0x200002 |

成功条件（伪代码）：`perform()==0 && RESPONSE_CODE==200`，否则置错误码 `0x16`。

**但**：`TK_LayerFirstLogin::onLoginWithPath` 确实调了 `CCHttpClient::send`（0x1d04334），
而我们抓到的那个 `/&devid=...` 请求到达桩时，**`curl_easy_perform` 钩子没有触发**
（整轮只触发过一次，是 `minres.json`）。所以那个请求要么来自别的路径，
要么是 worker 派发被卡住。这是下一步要定位的点。

### 已排除的假设（23:55 更新）

| 假设 | 验证方式 | 结果 |
|---|---|---|
| 桩的响应 framing 有问题 | 独立 socket + 真实 `curl` 读同一响应 | ❌ 两者都正常，`HTTP/1.1 200` + 合法 JSON |
| 立刻关连接导致读不到 body | `--linger` 0.3/0.5/1/2 秒、`--keepalive` | ❌ 都无变化 |
| 观察窗口太短 | 窗口拉到 120~125 秒（超时只有 60 秒） | ❌ 仍无回调 |
| 回包内容不对 | 按 `0x1d0872c` 的 schema 逐字段填 | ❌ 成功/失败分支都没进 |

现象：请求到达桩、桩回 200，但客户端**既不走成功分支也不走失败分支**
（`onHttpMsgRecv`、`notice_request` 都不触发），像是卡在传输调用里。

### 下一步（按性价比）

1. 用修好的桩重跑一遍回包扫描，窗口给 120 秒，看 `onHttpMsgRecv`(`0x1d08dc0`) 是否触发；
2. ~~若仍不触发~~（已确认不触发），改用 **REA 反编译 `processGetTask`**（`0x1f0af24`）确认 libcurl 的
   perform/getinfo 到底是哪几个地址（我按调用序猜的 `0x20011bc`/`0x20013f8`/`0x2010f80`
   都在 0.0s 返回 0，显然不是真正的传输调用）；
3. 顺便让桩支持 HTTP/1.0 与不带 `Connection: close` 两种响应，排除 framing 因素。

---

## 2026-10-24 18:25 更新：回包契约已完全拿到

```
GET /&devid=<uni>&version=<ver>&qdevid=<devid>      (由 TK_LayerFirstLogin::onLoginWithPath 发出)
回包 JSON:
  result      (int)      成败
  accid       (string)
  uid
  valid_time
  + 服务器列表（TK_ServerList::initList(Json&,bool) 解析）
```

接受后客户端会 `log("go to : TK_SceneServerList!")`、调 `onLoginSuccess()`、
**新建 SocketClient 连 :12380 的二进制协议**。之后还有：

```
check_unify_account?accid=<accid>&valid_time=<%ld>&ticket=<ticket>
privacy_policy?accid=<accid>&opt_type=1
```

**触发方式已简化**：不需要 `Java.perform` 了，直接在 frida 里
`Interceptor.replace` 掉 `getUniString`/`getQDevid` 后，纯 native 调用
`TK_SDKManager::login(CCArray)` 即可（实测请求成功发出）。

### 仍然卡住的一点

回包 200 送达、内容正确，但 `TK_LayerFirstLogin::onHttpMsgRecv`（`0x1d08dc0`）
**不被派发**。下一步就查这一层：

```js
// 看 HTTP worker 是否完成、返回了什么状态
Interceptor.attach(at(0x1f0af24), {            // processGetTask
  onLeave(r) { send({ ret: r.toInt32() }); }   // 第 4 个参数 int* 里还有状态码
});
Interceptor.attach(at(0x1f0ab20), {            // dispatchResponseCallbacks
  onEnter(args) { /* 记录队列长度 */ }
});
```

排查方向（按可能性排序）：
1. 我们 mock 的连接关闭时机 → 换 `keep-alive` / 延后 close / 用 HTTP/1.0；
2. 客户端读 body 需要额外头（如 `Content-Type`、`Accept-Ranges`）；
3. `dispatchResponseCallbacks` 的队列被别的失败请求卡住（先清空 mock 的其他 404）。

---

## 未解的问题（唯一的一个）

登录回调已经能伪造，客户端会发出真实请求：

```
GET http://10.0.2.2:12380/&devid=pkqtest001&version=9.7.1&qdevid=fakedevid0001
```

回包 schema 已从 `TK_SceneLoginBackground::onHttpMsgRecv`（`0x1e4dbf8`）挖出：

```json
{"type": <int>, "title": ..., "url": ..., "content": ..., "button1": ..., "button2": ...}
```

**但回了 `{"type":"0"}` 之后客户端不再发任何请求**，且 `TK_ServerList::*` 的那些解析函数
一个都没命中。所以还没确定：

1. `type` 的取值语义（0 vs 1/2/3）；
2. 这个回包到底是"更新提示"还是"登录/服务器列表"；
3. 客户端真正的响应处理者是谁（`onHttpMsgRecv` 也没被 hook 到，说明连它都不是）。

---

## 直接跑这一步

```bash
cd ~/pi-cwd/20261023/pkq/server
adb shell am force-stop net.crimoon.pm.quickgame
adb shell am start -n net.crimoon.pm.quickgame/com.crimoon.common.SplashActivity
sleep 34; adb shell input tap 562 1917     # 进入游戏
sleep 4
/tmp/pkq-venv/bin/python tools/frida_version_sweep.py --attempts 6 --gap 4 --first-wait 95
grep -aE '^\[|  ->|  seq' /tmp/pkq_http.log | tail -20
adb exec-out screencap -p > /tmp/pkq_type_scan.png
```

- `frida_version_sweep.py` 会抓住 `sendMainVersionCheck`（`0x1e4d704`）第一次自然调用时的
  `this`，之后**手动反复调用** —— 把每轮 60 秒的冷却压到 2~4 秒。
- 桩会按 `data/client_http/index.html.seq` 逐行回 `type=0/1/2/3`（带完整字段）。
- 观察点：每个 attempt 后 `screencap` 有没有弹更新框 / `/tmp/pkq_http.log` 有没有新请求。

### 如果还是没有后续请求

改用**统一入口**拦截，别再猜函数：

- hook `cocos2d::extension::CCHttpClient::send`（`0x1f0b8a8`）看客户端都发了什么；
- hook `cocos2d::extension::CCHttpClient::dispatchResponseCallbacks(float)`，在里面的
  回调目标上取 `CCHttpResponse`，直接读回包 body 与状态码；
- 或者用 REA MCP 对 `0x1e4dd40` 那段（`cmp w0, #0x1` 附近）做伪代码，看 `type==0`
  和 `type==1` 分别跳去哪。

---

## 已知不work的路（别重复踩）

| 思路 | 结果 |
|---|---|
| 改 `platform_config.xb` 把渠道改成 `ACCOUNT_TYPE_NORMAL` | 无效，Java 侧 `getSrcType()` 仍返回 100 |
| 打补丁让 `getStringForKeyJNI` 直接返回空串 | 启动即 SIGSEGV |
| 补丁 `NSGameHelper::getSrcType()` 返回 0 | 仍走 `Begin Sdk Login` |
| 改已安装 `base.apk` 的资产（即使修 CRC） | 下次开机整包被删（v1 签名失效） |
| frida `Java.perform`/`scheduleOnMainThread`/hook framework 类 | `FindClass` 走 boot loader，必然 abort |

---

## 2026-10-25 23:40 ★ 双向字节代理确证：帧**确实送达了客户端**

新工具 `tools/byte_proxy.py`（串在客户端与服务端之间的双向日志代理，无需 root），
把服务端挪到 12381，代理监听 12380：

```bash
./build/pkq-server --port 12381 --http-ports 80,11010 --advertise-ip 127.0.0.1
python3 tools/byte_proxy.py --listen 12380 --target 12381
```

抓到的完整会话（逐字节）：

```
#2 C->S 17B  00 0c 00 30 0d 00 05 "9.7.1"  |  00 05 00 27 1d
#2 S->C  8B  00 08 00 30 0e 01 00 32
#2 S->C  5B  00 05 00 27 1e
#2 closed
```

**结论有三条**：

1. 客户端把 `cs_version` 和第一次心跳**放在同一个 TCP 段里**发出（17 字节）；
2. 我们的两帧（版本回包 8B、心跳回包 5B）**都完整送达**，长度/命令号/载荷都对；
3. **客户端收到后立刻关闭连接**（`#2 closed`），既没有打印 `proto rev 12302`，
   也没有发 `cs_account_login`。

所以问题**完全在客户端侧的解析/分发**，不在网络、不在我们的编码。

### 下一步

既然送达已确证，接下来只需回答"为什么收到后立刻关闭"。候选：

1. 版本回包需要一个**更长/不同**的载荷（我们只给 3 字节，也许它还要读别的字段）；
2. 客户端把"版本回包 + 心跳回包"两帧连续到达，但它的分发器处理完第一帧后
   状态被破坏，于是关闭；
3. 它要求版本回包在**心跳之前**单独到达（我们的两个回包紧邻发出）。

最小验证：让服务端**把心跳回包延迟 1 秒**（`PKQ_REPLY_DELAY_MS` 只管统一延迟，
可以加一个只延迟 0x271d 的开关），看客户端是否就不再关闭。

### 23:55 更新：两帧相邻假设已排除；长度扫描需要每次点击

- 加了 `PKQ_HEART_DELAY_MS`（只延迟心跳回包）：版本回包 8B 单独到达（08 秒），
  心跳回包 1.5 秒后到 —— 客户端**仍然立刻关闭**。所以"两帧相邻"不是原因。
- 加了 `PKQ_VERSION_LEN_SWEEP`（回包载荷按 3/9/17/33/65 字节轮转）。
  但客户端**每次重连只发心跳、不再发 cs_version**，所以每轮扫描都需要重新点一次
  「进入游戏」。一次跑只覆盖了一个长度。

### 本轮结束时的状态

| 环节 | 状态 |
|---|---|
| HTTP 登录 / 选服 / 资源检查 | ✅ 真契约实现，客户端正常渲染 |
| TCP 连接、`cs_version`、心跳（双向） | ✅ 代理逐字节确证 |
| 版本回包送达 | ✅ 代理确证（8B，`00 08 00 30 0e 01 00 32`） |
| 版本回包被分发 | ❌ 客户端收到后立即关闭连接，无 `proto rev 12302` |
| `cs_account_login` | ❌ 未触发 |

### 下一次要做的（明确、可执行）

1. **长度扫描改成多轮点击**：每轮点一次「进入游戏」再读日志，
   依次覆盖 3/9/17/33/65 字节（脚本化，约 5 分钟）；
2. 若长度都不是原因，就把 `SocketClient` 收包线程里"关闭连接"的那条路径找出来
   （搜 `shutdown`/`close` 调用点，看它在什么条件下触发），
   它会直接告诉我们客户端在哪一步判定失败。

## Round 2026-10-28 ~02:30 (真客户端第 N 轮, continuation #16-#18)

### HTTP 登录链修复：`accounttype` 字段缺失

- **现象**：客户端点「进入游戏」后卡在 title/选服，logcat 报
  `org.json.JSONException: No value for accounttype`（00:42:06.207）。
- **反编译依据**：`classes2.dex` → `SDKManager.toGetLoginRepost`（SDKManager.java:408）
  用 `JSONObject.getString("accounttype")` 读登录回报，**无 fallback**，
  异常直接打断 SDK 登录回报流程，后面的选服/连 TCP 都不会发生。
- **修复**：`src/http_gateway.cpp` `BuildLoginReply` 增加 `"accounttype":"0"`；
  同步更新 `src/main.cpp` self-test 断言。
- **验证**：修复后整份 logcat 中该异常出现 **0 次**；HTTP 登录 POST 200（209B），
  客户端推进到服务器列表并建立 TCP 会话。

### 模拟器环境恢复（非协议问题）

- GLThread 全部休眠、点击无响应 → `adb reboot` 恢复；
- 重启后 DNS 配置丢失（`configcdn.quicksdk.net` 解析失败）→ 补 `net.dns1` 类 props；
- `adb reverse tcp:80` 需要先 `adb root` 才能绑 80 端口。

### 本轮真客户端最远进度（srv.log 字节级）

```
[net] session 1 cmd=0x300d in=7B  -> out=3B      cs_version
[net] session 1 cmd=0x2711 in=153B -> out=86B    cs_account_login
[net] session 1 cmd=0x2720 in=20B -> out=1B      cs_rolename_check
[net] session 1 cmd=0x2713 in=21B -> out=1B      cs_account_create
（选精灵界面, 点确定 (560,2110)）
[world] role_select_ger role=4 type=5020 -> 1
[net] session 1 cmd=0x27c6 in=2B -> out=1B       cs_role_select_ger
（随后 ~1027 条加载命令全部应答：0x2e19/0x28a1/0x2969/0x296c/0x5b09/
 0x490d/0x48a9/0x28ab/0x2af9/0x283e/0x285e/0x285c/0x4cfd/0x265b/0x4d59/
 0x4d5b/0x4d5d/0x5ea3/0x266a/0x4dbd ... 然后回到 10s 心跳）
```

- **崩溃检查**：tombstone 最新仍是 tombstone_27（本轮无新崩溃）。
- **当前卡点**：加载链跑完后客户端画面停在实验室选精灵场景，
  **没有进入主城**，只剩心跳。下一步要找 loading index 14 之后
  客户端还在等的加载项（候选：0x3a9c magicbook / 0x3b61 trSpecial_info /
  0x4cf7 / 0x4cfd / 0x4dbd 的真回包布局）。
- 基线：self-test 全过、ctest 1/1、vertical_slice(新账号) 13 项 ALL CHECKS PASSED。

## Round 2026-10-28 ~03:20 (continuation #21)

- 选精灵转盘：点精灵 (525,960) → 详情卡 → 确定 (525,2130) →
  `session 3 cmd=0x27c6 in=2B -> out=1B` 触发，加载链 ~219 条命令全部应答。
- **新发现（重试信号）**：加载链尾部客户端**重复发送**同一命令 ——
  `cs_gather_get_list(0x2d51 in=1B out=31B) ×5`、
  `cs_gather_manual_info_for_tag(0x2d54) ×5`、`cs_pkqBook_bit_flag(0x608e) ×5`、
  `cs_race2_knockout_fighter(0x348b in=4B out=2B) ×4`。
  重复 = 客户端 handler 没接受我们的回包（读到布局不匹配/EOF 丢弃后重试）。
- 我方 `0x2d51` 回包 = `u8 0` + 5×(`u16 0`+`u32 0`) = 31B，与 protocol.yaml 契约
  （ReadUINT8 + 5×(ReadUINT16,ReadUINT32)）一致但客户端仍重试 —— 需要对
  `TK_DataShowPic::sc_gather_get_list` 反汇编核对真实读取顺序/个数。
- 无新 tombstone；画面仍停在实验室/详情卡（无确定按钮），未进主城。

## Round 2026-10-28 ~06:50 (continuation #24)

### 修复：初始精灵 gerID 恒 0 → 客户端 `UID:0 ger instance not exist` ×121

- **现象**：加载后 logcat 连刷 `UID:0 ger instance not exist.`(121 次)，
  客户端停在实验室不进主城。
- **反编译依据**：`TK_GerManager::sc_ger_info (0x1eaf2c8)` 逐条
  `ReadUINT64(uid)` → `getGerDataByUID(uid) (0x1ea131c)` → 空则
  `CCLog("UID:%llu ger instance not exist.")`(字符串 @0x2402ee0)。
- **根因(代码链)**：`OnRoleSelectGer` push 的 starter `Ger.id=0`(默认值)；
  `Repository::SaveGers` 只做 `UPDATE ger ... WHERE id=?4`，id=0 **不命中任何行**，
  精灵永远不落库、客户端看到的 gerID 恒 0 → 121 次 UID:0 查找失败。
- **修复**：`SaveGers(Role&)` 对 `id==0` 的新精灵改走 INSERT 并回填
  `sqlite3_last_insert_rowid`（与 CreateRole 相同）；签名从 const 改为可变。
- **验证**：重建后 DB 中 `ger` 行 id=1/2 正常生成；`self-test`/`ctest`/`vertical_slice`
  （新账号，跑在新二进制上）全绿；本轮客户端加载期 `ger instance not exist`
  从持续刷屏变为仅在 06:46:57 一波后停止。

### 本轮其余证据

- 服务端重启（新二进制 PID 41912）+ `data/pkq.db` 重置（备份 data/pkq.db.bak_uid0，
  旧 role 的精灵行已被 id=0 bug 永久丢失无法自愈）。
- 真客户端流程：force-stop → am start → (562,1917) → forge（venv 重建 /tmp/pkq-venv
  + frida 16.7.19）→ (539,1917) → (537,2070) → 选精灵 (525,960) → 确定 (525,2130)
  → `session 3 cmd=0x27c6 in=2B -> out=1B`，加载链 497 条。
- **仍未进主城**：画面停在实验室详情卡（无确定按钮）。加载期仍有一波
  `UID:0`（121 次，06:46:57 集中爆发）+ 一条 `UID:516972769312`（垃圾指针值当 uid），
  说明还有别的回包在引用 ger UID 0 —— `getGerDataByUID` 有 27 个调用点
  （`0x113b998/0x113ccd4/0x11ad384/...`），下轮排查是哪个加载链回包
  （候选：formation/pos/equip 类）引用了 uid 0。
- 基线：self-test 全过、ctest 1/1、vertical_slice(新账号) ALL CHECKS PASSED。

## #24 续：`cs_ger_pos_list` 真回包（0x28ab）

### 现象
上一轮修掉 `SaveGers` 的 id=0 后，DB 里 ger 行已有 id=1/2，但客户端仍在加载期
刷 `UID:0 ger instance not exist.`，且服务端对 `0x28ab` 只回 2 字节。

### 反编译依据（`libgame_arm64.so`）
- `TK_TeamData::sc_ger_pos_list @0x1e80b14` 的读序：
  1. `sc_ger_pos_list_readList @0x1e806d8`：
     `ReadUINT16`(flag) —— **flag==0 直接 `return 1`**（空阵位，不读后续）；
     flag!=0 时 `ReadUINT64`(uid) → `TK_GerManager::getGerDataByUID(uid)`，
     然后 `ReadUINT8`(pos，客户端按 pos-1 取下标)，再 `ReadUINT16`(子组数)；
     `0x1e80980: uxtb w0` 后 `cbz w0 → 0x1e80a80 (return 0)`。
  2. 回到主函数：`ReadUINT8`(saved_tag) → `PM_NewTeamManager::cs_ger_saved_tag`
     → `ReadUINT8` → `PM_NewTeamManager::recieve_icon @0x191764c`
     （`ReadUINT16` 图标数 + 每条 2 字节）。
- 旧桩只回 `u8 0 + u8 0`（2B）：flag 读成 0 就 return，`saved_tag` 与图标块全部
  越界读，客户端也就永远不知道哪个精灵上阵。

### 修复
`src/world.cpp` 新增 `World::OnGerPosList`（`kCmdGerPosList = 0x28AB`，在
`HandleCommand` 里优先于 generated 桩），用 `RoleOf(session)` 回真实数据：
- 有精灵：`u16 flag=1` + `u64 ger.id` + `u8 pos=1` + `u16 0`（子组为空；
  `readList` 的返回值被主函数忽略，因此 return 0 无害）
- 无精灵：`u16 0`
- 尾部固定 `u8 saved_tag=0` + `u8 0` + `u16 0`（图标数 0）

### 验证
- 构建绿；`self-test` 全过、`ctest` 1/1、`vertical_slice(新账号)` ALL CHECKS PASSED。
- 直连探测（未登录会话）：`0x28ab -> 6B 000000000000`（= u16 0 + u8 0 + u8 0 + u16 0），
  确认走的是新 handler 而不是旧 2B 桩。

## #24 续：账号服务 HTTP 兜底（`/v1/*`、`/v2/*`）

### 现象
真客户端 forge 登录后完全不发 `cs_version`，logcat 里 native 层打：
```
E cocos2d-x debug info: received server list response!
E cocos2d-x debug info: couldn't connect to the account server.
```
服务端日志显示客户端在此之前请求了两个我们没实现的接口：
```
[http] POST /v1/api/init          -> 404
[http] POST /v2/users/checkVersion -> 404   (×4)
```

### 修复
`src/main.cpp` `RouteHttp`：`path` 前缀为 `/v1/` 或 `/v2/` 时返回
`{"result":0}`（客户端对这两个引导接口只看 `result`），不再落到 404。

### 验证
构建 + 三套基线全绿。客户端 `couldn't connect to the account server`
是否消失、是否重新发出 `cs_version` **仍未确认**（见下）。

## #24 续：模拟器环境（本轮最大时间消耗）

- `adb reboot` 后 GLThread 恢复、QuickSDK `LoginActivity` 正常弹出，
  `TK_SDKManager::getInstance @0x1165820` 返回有效指针
  （打印 `instance=0x74bb254a30 [p+0x18]=0x754b30b9b0`）。
- **reboot 前**的状态是坏的：`getInstance` 内部 `ldr x19,[0x2c20000+0xc40]`
  拿到的是字符串样垃圾（`0x6972632f6d6f73` = "som/rici"），
  `fire()` 与直接调 `getInstance()` 都在同一条指令上 access violation。
  → 该全局槽非 0 说明进程运行时状态已被破坏，不是我们服务端的问题。
- **DNS/hosts 结论（重要）**：把 QuickSDK 域名写进 `/system/etc/hosts` 指向
  **真实 IP** 会让客户端拿到**真实服务器列表**（`received server list response!`），
  然后它去连真服、再也不会连我们的 12380。正确做法是让这些域名
  解析失败或指向本机 mock；本轮最后已恢复原始 hosts（`127.0.0.1 localhost` +
  `::1 ip6-localhost`），SDK 依然能初始化并弹登录框。
- `tools/frida_forge_once.py` 的首次 `fire()` 原来是裸调用，SDK 未就绪时
  直接抛 `RPCException` 退出。现已改为最多 5 次、间隔 4s 的抑制重试，
  全部失败才返回 1 并 detach。

## #24 续：forge 路径与账号服务回调的真实依据

### `TK_SDKManager::login(CCArray*)` 有两条完全不同的分支
`@0x116161c`（`libgame_device.so` 与 `reverse/work/libgame_arm64.so` 同址）：

```
1161638: bl CCArray::objectAtIndex(0)      ; x21 = 元素 0
116164c: bl CCString::getCString           ; 元素 1 -> strlen -> 存到 this+0x20
1161668: ldr x0, [x19, #0x18]              ; this->m_pLoginLayer
116166c: cbz x0, 0x11616b4                 ; 空 -> 走「重置」分支
1161684: bl __dynamic_cast                 ; 转成 TK_LayerFirstLogin*
11616b0: b TK_LayerFirstLogin::onLoginWithPath(cstr0, this+0x20)
```
- `[this+0x18]` **非空** → 直接 `TK_LayerFirstLogin::onLoginWithPath(arg0, arg1)`。
- `[this+0x18]` **为空** → `0x11616b4` 起：`getChildByTag(101)` 后
  `TK_RoleData::destroyInstance` / `TK_ServerList::destroyInstance` /
  `SocketClient::destroyInstance`、`CCUserDefault::setBoolForKey(..., false)`、
  `TK_SceneLoginBackground::scene()` —— 即**把已建立的连接全部销毁回登录背景**。

frida 实测（2026-10-28 08:3x，客户端刚启动）：
```
inst=0x74bb3733a0 [inst+0x18]=0x754b306eb0
onLoginWithPath this=0x754b306eb0 arg0= arg1=pkqtest001
```
→ `tools/frida_forge_once.py` 的 fire 确实走对了分支，`arg0` 为空串，会回落到被
`Interceptor.replace` 掉的两个 JNI 字符串（`GET_UNI_STRING` / `GET_QDEVID`）。

### "couldn't connect to the account server." 的触发条件
字符串在 `.rodata @0x2377c98`，唯一带 `#0xc98` 的打印站点是
`TK_LayerFirstLogin::onGuestHttpMsgRecv` 内：
```
1d05124: ldr w1, [x2, #0x40]     ; CCHttpResponse::m_nStatusCode
1d05128: cmp w1, #0xc8           ; 200
1d0512c: b.eq 0x1d051f8          ; 200 -> 成功分支
1d05130: TK_Message::removeALLMessage()
1d0516c: TK_Message::showMessage(TK_TextMgr::getText(...))
1d05188: CCLog("couldn't connect to the account server.")
1d051cc: TK_LayerFirstLogin::onLoadingProgress(...)
```
**即：只要游客 HTTP 的状态码不是 200 就打印这条**。之前我们看到它，是因为
`/v1/api/init`、`/v2/users/checkVersion` 都返回 404。

### 三个条件同时就绪后的结果
`hosts` 把这些域名指到 `127.0.0.1` + `adb reverse tcp:80` + gateway 对
`/v1/*`、`/v2/*` 回 `{"result":0}`，三者**同时**生效后：
```
[http] POST /v1/api/init -> 200   (×3)
```
但这轮客户端仍然**没有**发出 `cs_version`（`cmd=` 计数 0），并且进程在 forge
期间崩成了 SIGABRT（见下）。注意：只改 hosts 或只改 gateway 都不行，
这一条是三者必须同时具备的验证。

### 新崩溃：tombstone_28（SIGABRT，不是段错误）
```
Abort message: 'JNI DETECTED ERROR IN APPLICATION: java_class == null'
#05 art::Runtime::DetachCurrentThread
#06 art::JII::DetachCurrentThread
#07 libgame.so 0x1f747f0   ; cocos2d::JniHelper::getJavaVM 内 vtable+0x28 = DetachCurrentThread
#08 pthread_key_clean_all -> pthread_exit -> __pthread_start
```
`0x1f747ec: ldr x1,[x1,#0x28]` → `0x1f747f0: blr x1`，就是线程退出时调
`DetachCurrentThread`。既然 abort 原因是 `java_class == null`，说明**有 JNI 调用
带着空 class 挂起了 pending exception**，线程一退就 abort。

下一个动作：把 `/v1/api/init`、`/v2/users/checkVersion` 的响应字段补全
（现在只有 `{"result":0}`）。路径字符串在 `classes2.dex` 里
（`/v1/api/init`、`/v2/users/checkVersion`、`/v2/users/checkLogin`、
`/v2/users/getdeviceuser` 等），需要反编译 dex 找解析这些响应的 Java 类，
按它 `getString/getInt` 的 key 逐个补。

## #24 续：客户端 HTTP 全通（本轮最大进展）

### 客户端内置的三条服务器 URL（frida 直接读出来）
`TK_SDKManager::getLOGIN_SERVER_URL @0x11613d8` 就是 `ldr x0,[x0,#0x38]; ret`，
所以可以直接读成员。实测（实例 `0x74bb372990`）：

```
login    (+0x38) = http://127.0.0.1:12380/
resource (+0x30) = ""
update   (+0x40) = http://127.0.0.1/pm/chn/
notice   (+0x50) = http://127.0.0.1:11010/notice?type=1
```

→ 客户端**用 12380 端口做账号 HTTP**，不是 80。之前一直把 12380 留给
`tools/byte_proxy.py`（TCP 转发到 12381），于是登录 HTTP 被当成游戏帧解析掉，
客户端只会得到 `couldn't connect to the account server.`。

### 三条设置必须同时成立
`adb reboot` 会清掉 `adb reverse`，这一点之前漏了，导致「改了 gateway 也不生效」：

```bash
# 1) gateway 必须同时在 12380 上听 HTTP（12380 原来是 byte_proxy 占着）
pkill -f byte_proxy
./build/pkq-server --port 12381 --http-ports 80,11010,12380 \
    --advertise-ip 127.0.0.1 --db data/pkq.db
# 2) reboot 后所有 reverse 都要重设
for p in 80 11010 12380 12381; do adb reverse tcp:$p tcp:$p; done
# 3) QuickSDK 域名指向本机（不能指向真实 IP，否则客户端拿真服列表）
#    /system/etc/hosts: 127.0.0.1 sdkapi00.quicksdk.net / sdkapi00.sdk.quicksdk.net
#    / serverip.sdk.quicksdk.net / configcdn.quicksdk.net / sdkreport.quickapi.net
#    / and-api.ghzs.com
```

### 结果：登录 HTTP 链全部 200
```
[http] POST /v1/api/init      -> 200 (12B)
[http] POST /v2/users/checkVersion -> 200 (12B)   (×2)
[http] GET  /&devid=pkqtest001&version=9.7.1&qdevid=fakedevid0001 -> 200 (209B)
[http] GET  /update_new?name=net.crimoon.pm.quickgame&projectID=0   -> 200 (82B)
[http] GET  /select?accid=0&serverID=1                              -> 200 (2B)
```
`GET /&devid=...` 就是游客登录回报（`BuildLoginReply`，209 字节），
`/select` 说明客户端已经接受了这台服务器。**这是第一次在同一条链上全部拿到 200。**

### 仍未跨过的一步：TCP 没有建立
`srv.log` 里 `cmd=` 计数为 0，没有 `session N open`；客户端焦点仍在
`com.quickgamesdk.activity.LoginActivity`，且进程号在几轮里变化
（说明它被杀/重启过）。下一步要 hook `cocos2d::extension::SocketClient`
的 connect/send（`0x1129ba8` 附近有 destroyInstance 等符号），
把客户端真正要连的 `host:port` 打出来，再决定是改 `server_list` 的端口
还是再补一条 `adb reverse`。

## #25：TCP 协议链首次打通（本项目的分水岭）

### 三个根因，缺一个都到不了这里

**1. 渠道 SDK 从未初始化，任何 native 伪造都会被它拒绝**
```
E channel.quickgame: login failed content：请先初始化
```
`QGManager.init(Activity, String, QGCallBack)` 依赖真实渠道服务器，
在我们这套本地 mock 下必然失败；于是 `TK_SDKManager::login` 与直接调
`TK_LayerFirstLogin::onLoginWithPath` 都拿不到有效身份。
坏消息是这条错误只出现在 Java 日志里，native 层只表现为
`access violation`（fire 崩）或静默不动。

**解法**：`tools/frida_forge_sdk.py` 用 `device.spawn` 在进程启动时 hook
`com.quickgamesdk.QGManager`：
- `init(...)` → 立刻 `callback.onSuccess()`
- `login(...)` / `slienceLogin(...)` → 立刻 `callback.onSuccess()`
- `getUID/getUserName/getLoginToken/getAuthToken/getChannelId/getLoginType/...`
  → 固定值（`pkqtest001` / `pkqtesttoken0001`）
完全不碰 quicksdk.net，因此与 DNS、hosts、adb reverse 都解耦。
实测日志：`init(...) -> forced success` / `login() -> forced success` /
`getUID -> pkqtest001`。

**2. `/loginquick` 未实现**
客户端拿到渠道身份后请求：
```
GET /loginquick?uid=pkqtest001&access_code=5375...|||134|||0125...|||pkqtest001|||43d4...&accounttype=134&devid=...&version=9.7.1
```
原来返回 404。`src/main.cpp` 现在让它与 `"/"` 共用同一套应答
（`BuildLoginReply`：`result/accid/uid/valid_time/server_list/accounttype/
login_history/age/login_ticket/...`），只是账号参数取 `uid` 而不是 `devid`。

**3. 游戏帧全打到 12380，被 HTTP 监听器吃掉**
客户端内置的登录地址是 `http://127.0.0.1:12380/`
（`TK_SDKManager::getLOGIN_SERVER_URL @0x11613d8` = `ldr x0,[x0,#0x38]`），
但它的**游戏 socket 也连 12380**，不是 `server_list` 里给的 12381。
旧代码把 HTTP 端口设成 `http_only`，于是出现：
```
E cocos2d-x debug info: socket recv thread start!
E cocos2d-x debug info: >>> proto sent 10013, expect rev 10014
E cocos2d-x debug info: socket send succeed!
E cocos2d-x debug info: socketRecvThread Error: 0 0
E cocos2d-x debug info: socket is connect : 0
```
`ServeConnection` 本来就会用前 4 字节区分 HTTP 与帧，所以把 HTTP 监听
从 `serve_forever(fd, true, ...)` 改成 `false` 即可同时接两种协议。

### 打通后的完整链路（一次会话，220 条命令）
```
[net] session 2 cmd=0x300d in=7B  -> out=3B     cs_version
[net] session 2 cmd=0x2711 in=153B-> out=86B    cs_account_login
[net] session 2 cmd=0x2720 in=26B -> out=1B     cs_rolename_check
[net] session 2 cmd=0x2713 in=27B -> out=1B     cs_account_create
[net] session 2 cmd=0x3b63 in=2B  -> out=1B
[net] session 2 cmd=0x2775 in=0B  -> out=205B   cs_role_info
[net] session 2 cmd=0x3b61 in=0B  -> out=6B     cs_trSpecial_info
[net] session 2 cmd=0x27b1 in=0B  -> out=7B
...                                             (加载链)
[net] session 2 cmd=0x27c6 in=2B  -> out=1B     cs_role_select_ger（选初始精灵）
[net] session 2 cmd=0x28a1 in=0B  -> out=158B   cs_ger_info
[net] session 2 cmd=0x28ab in=0B  -> out=17B    cs_ger_pos_list（本轮新真回包生效）
```
客户端侧同时能看到 `proto rev 10014`（心跳往返成功）与
`loading index 12 TRSPECIAL_INFO / 13 GALACTICA_WAR / 14 SC_MAINTASK_INFO`
（15 个加载阶段全部走完）。

### 仍未解决：`UID:0 ger instance not exist` 121 次
DB 侧是干净的：
```
ger: id=1..4, role_id=1..4, type_id=5020   （没有 id=0 的行）
```
0x28ab 回的 17 字节正是新实现的
`u16 flag + u64 ger.id + u8 pos + u16 0 + u8 + u8 + u16`（2+8+1+2+1+1+2=17），
所以它引用的 uid 是真实的 4，不是 0。**说明还有另一条回包在写 uid 0**。

定位工具已就绪：`tools/frida_trace_uid0.py` 会 hook
`TK_GerManager::getGerDataByUID @0x1ea131c`、在 uid 命中 0 时取
`Thread.backtrace(6)` 并去重统计调用方。下一轮的操作顺序是：
起客户端 → **先把探针 attach 上** → 再走选精灵触发加载链
（本轮是先跑完加载才 attach，`total=0`，抓了个空）。

### 补充（同一轮的第二次尝试）
把探针提前挂上再选精灵时，`getGerDataByUID` 的 `total=0`，且
`grep -c "ger instance not exist"` 为 **0**。原因是那一轮的 tap 序列
少了「选服」和「创建角色」两步，`cs_role_select_ger (0x27c6)` 根本没发出，
加载链只走到 `cs_role_info`（15 条命令）就停了 —— **没有触发就没有 UID:0**。

所以 UID:0 的复现条件是完整走完
`562,1917 → 539,1917 → 540,2070 → 540,1300 → 486,971 → 538,2106`，
并且探针必须在 `486,971` 之前 attach。

## #25：UID:0 根因 = `cs_mirage_gerlist (0x4dbd)` 回空包

### 定位手段（frida backtrace 探针）
`tools/frida_trace_uid0.py` hook `TK_GerManager::getGerDataByUID @0x1ea131c`，
uid 命中 0 时取 `Thread.backtrace(6)` 并按调用方去重。抓到的唯一调用方：

```
0x...dc978  PM_TeamShadowManager::sc_miriage_gerlist(SerBuffer*)+0x168
0x...dcb0c  PM_TeamShadowManager::onServerMsgRecv(...)
0x...1e0a238 cocos2d::extension::SocketClient::dispatchResponseCallbacks
```
复现条件（很重要，两次踩坑）：
1. 完整走完六步点击 `562,1917 → 539,1917 → 540,2070 → 540,1300 → 486,971 → 538,2106`；
2. 探针必须在 `486,971` **之前** attach —— 否则 `total=0`，抓空。

### 反汇编依据
`PM_TeamShadowManager::sc_miriage_gerlist @0x1bfd810`：
```
1bfd850: bl  SerBuffer::ReadUINT16(&count)     ; [sp+0x74]
1bfd858: ldrh w0, [sp, #0x74]
1bfd85c: cbz w0, 0x1bfd9c8                     ; count == 0 -> 直接走函数尾声
1bfd9c8: (栈保护检查 + 恢复寄存器 + ret)        ; 空分支不再读任何字段
```
`protocol.yaml` 里这条命令的 `response_fields` 原来是 **`[]`**，于是
`generated_handlers.cpp` 回了 **0 字节**。客户端 `ReadUINT16` 越界读，
拿到的不是 0，就进了循环去读 uid，读出来全是垃圾 → 27 次
`UID:%llu ger instance not exist`。

### 修复
`protocol.yaml` 的 `cs_mirage_gerlist` 改成 `response_fields: ['ReadUINT16']`
并注明依据；重新跑 `tools/gen_stubs.py` 生成
`Handle_PM_TeamShadowManager__cs_mirage_gerlist` → `out->WriteU16(0)`。

### 验证（探针直接对比）
```
修复前: stats getGerDataByUID total=29 missing=27
修复后: stats getGerDataByUID total=2  missing=0
logcat "ger instance not exist": 121 次 -> 2 次
```
`loading index` 依然走满 12/13/14，`srv.log` 里 `0x4dbd -> out=2B`，
之后只剩心跳 —— 加载链没有因此停摆。

### 顺带确认的两条
- `PM_CommonDataManager::sc_pkqBook_bit_flag @0x12185f8` 就是一条 `ret`
  （`d65f03c0`），`response_fields: []` 是**对的**，空包不会越界。
  它的 `0x608e` 重复 5 次是客户端自己的轮询，不是回包被拒。
- `PM_LayerKingRaceInterface::sc_race2_knockout_fighter @0x16669c0`
  开头读一个 `ReadUINT16`，当前 `out=2B` 已经够用。

### 当前停在哪
修完这轮客户端停在 `go to : TK_SceneServerList!`（选服场景），
`tap 539,1917` 没再触发 `cs_version`。下一步要么换坐标，要么用
cocos 场景树找按钮的真实 bounding box。

### 加载链走完后客户端退回 `TK_SceneServerList`
`0x4dbd` 修好后那轮：`cs_role_select_ger` 成功、加载链 220 条、
`loading index 12/13/14` 全过、`getGerDataByUID` 只被调 2 次且都成功，
但随后 logcat 出现 `go to : TK_SceneServerList!`，之后只有一个会话在发心跳
（`0x271d`），`tap 539,1917` 与 540,{2000,2070,2130,2170} 都不再产生
`cs_version`。

排查记录：
- `PM_CommonDataManager::sc_pkqBook_bit_flag @0x12185f8` 只有一条 `ret`，
  `0x608e` 的 ×5 是客户端轮询，不是回包被拒。
- `TK_SceneServerList::onChangeAffirmClicked @0x1cb6de8` 读的是 `CCEditBox::getText()`
  （改名确认），**不是**「进入游戏」按钮，别拿它当入口。
- 客户端全程在重试 `POST /logstores/plugin_main/shards/lb`（阿里日志 SDK），
  每秒数次且一直 404。虽然它不该影响协议，但确实在刷 socket 线程，
  因此现在对 `/logstores/*` 返回 `{}`、对 `/generate_204` 返回 204。

下一步优先级：先确认退回选服是不是**某条加载链命令回包内容不对**导致的
（比如 `0x266a out=1B`、`0x4dbd` 之后的收尾包），再看是否需要
`cs_mirage_platz`/队伍相关命令的真回包。

## #26：客户端停在 `PM_LayerCampaign`（实验室/教学层）且不吃点击

### 新工具：`tools/frida_dump_scene.py`（场景树 + 世界坐标）
uiautomator 对 cocos 渲染的界面完全无效（`null root node`），
Accessibility 也拿不到任何按钮。改成直接遍历 cocos 场景树：

```
director = cocos2d::CCDirector::sharedDirector()        # 0x1f35100
scene    = *(director + 0xb0)                            # 与 login 里 getChildByTag(101) 同源
children = CCNode::getChildren()  -> CCArray*            # 0x1f29940
```

两个坑（都踩过）：
1. `CCNode::getPosition @0x1f29938` 和 `CCNode::getContentSize @0x1f299c0`
   只是 `add x0,x0,#0x2c` / `#0x4c` 然后 `ret` —— **返回指针，不是 sret**。
   按 out-parameter 声明会读出未初始化内存，所有节点都显示 0x0 @ 0,0。
2. `position` 是相对父节点的，必须沿路径累加才能得到世界坐标。

类名可以从 vtable-8 的 `type_info` 取出（`typeinfo+8` 是 mangled name）。

### 实测结果
```
scene = CCScene
  └ PM_LayerCampaign            ← 不是 TK_SceneServerList
       └ CCLayer
            ├ CCScale9Sprite / CCSpriteBatchNode / 多个 CCSprite
            └ CCNode(tag=2001)
```
`PM_LayerCampaign` 的符号里有 `initTrainingRoom` / `createSlectGer` /
`enterSelect` / `conversationOver` / `onBattleClick` —— 这就是一直卡住的那个
「实验室」界面，不是主城。

按钮的世界坐标（cocos 坐标系，原点左下、y 向上）：
```
640,1639  188x70     ← 正中央，最像主按钮
640,1551  208x64     ← 正中央
910,1773  135x139
920,1802   82x82
```
按设计宽 1280 → 屏 1080 换算（scale=0.84375），`640,1639` 约对应屏幕
`(540, 957)`。

### 卡点：点击完全没有响应
试过的屏幕坐标全部无效（既无 `cs_*` 命令，也没有触摸相关日志）：
`540,{701,957,1031,1300,1800,1900,2000,2070,2130,2170,2200,2250}`、
`100,2200`、`980,2200`、`540,900`。
排查过的可能性：
- 屏幕熄屏 → **排除**（`mWakefulness=Awake`，`screen_off_timeout=2147483647`）
- 分辨率变化 → **排除**（`wm size` 仍是 1080x2340）
- 客户端崩溃/卡死 → **排除**（EGL 60fps 持续渲染、心跳 `proto rev 10014` 正常）

下一步：
1. hook `cocos2d::CCTouchDispatcher::touchesBegan`（或 `CCLayer::onTouchBegan`），
   先确定「点击到底有没有进到 cocos 输入层」；如果没进，问题在 Activity/窗口层；
   如果进了，说明是节点不可交互（引导态）。
2. 若有触摸但无响应，直接调用 `PM_LayerCampaign::conversationOver(nullptr)` 或
   `enterSelect()` 跳过对话态，看是否能推进到主城。

## #26：触摸被 QuickSDK 的遮罩窗口吃掉（当前真正的阻塞）

### 证据链：触摸根本没进应用
三层 hook 全部零事件，而同时键事件与系统输入都正常：

| 探针 | 结果 |
|---|---|
| `android.app.Activity.dispatchTouchEvent` | 无调用 |
| `android.view.View.dispatchTouchEvent` | 无调用 |
| `org.cocos2dx.lib.Cocos2dxGLSurfaceView.onTouchEvent` | 无调用 |
| `input tap` 退出码 | `0`（注入成功） |
| `getevent -pl` | 22 个 `ABS_MT_POSITION`，`/dev/input/` 12 个设备（设备正常） |
| `input keyevent VOLUME_DOWN` | 有反应（键通道正常） |
| `cmd statusbar expand-notifications` | 通知栏能展开（系统输入正常） |
| 客户端渲染 | EGL 稳定 60fps，心跳 `proto rev 10014` 正常 |

所以故障点在「系统把触摸投给谁」这一层，不在应用内部。

### 元凶：`SubPanel` 遮罩窗口
```
Window #7 Window{4f6f7aa u0 SubPanel:net.crimoon.pm.quickgame/com.crimoon.common.ProjectTK}
  mOwnerUid=10146   package=net.crimoon.pm.quickgame
  mAttrs={(540,1170)(wrapxwrap) gr=TOP START CENTER ty=APPLICATION_SUB_PANEL
          fmt=TRANSPARENT ...}
  fl=DIM_BEHIND NOT_FOCUSABLE FULLSCREEN SPLIT_TOUCH HARDWARE_ACCELERATED
  mParentWindow=Window{... ProjectTK}  mLayoutAttached=true
```
`DIM_BEHIND` + `NOT_FOCUSABLE` + `FULLSCREEN` 正好解释全部现象：
它全屏、吃掉触摸、但不拿焦点，所以 `mCurrentFocus` 一直是 ProjectTK，
键事件也照样进游戏 —— 客户端看上去「卡住」，其实是被遮罩挡着。

它是 **QuickSDK 的登录/加载遮罩**。SDK 的关闭动作在自己的回调里，
而 `tools/frida_forge_sdk.py` 把 `init`/`login` 直接答成 `onSuccess`，
那段关闭逻辑永远不会执行，遮罩就永久留在屏幕上。
（所以「重启客户端」也没用：每次 forge 都重新制造一次。）

### 已试过、无效的解法
- `Java.choose('android.app.Dialog')` 全部 `dismiss()`：抓不到（它不是 Dialog）。
- `WindowManagerGlobal.mViews` 里只有 2 个 `DecorView`、`flags` 读出 0。
- `WindowManagerGlobal.mRoots` 的 `mWindowAttributes` 读不到（`undefined`）。
- 直接调 `LoginActivity.finish()` 的脚本 JS 编译报错，尚未验证。

### 下一步（按可行性）
1. **hook `android.view.WindowManager.addView`**，在 SDK 添加
   `FLAG_DIM_BEHIND` 窗口时把返回的 `View` 记下来（或直接抛异常拒绝），
   这样之后可以精确 `removeView`，也不影响游戏自己的窗口。
2. **不调用 SDK 的 login**：只 hook `QGManager.init` 让它认为已初始化，
   然后直接调 native 的 `TK_LayerFirstLogin::onLoginWithPath @0x1d040f0`
   （`tools/frida_forge_direct.py` 已经会用这个入口）。SDK 不弹登录框，
   遮罩就不会出现。
3. 兜底：从 `dumpsys` 拿到的窗口层级判断遮罩是否可见，必要时用
   `adb shell am start` 重新聚焦游戏窗口来重建窗口栈。

### 跟进：遮罩已修掉，触摸仍未恢复 → 问题在注入路径
`tools/frida_forge_sdk.py` 现在 hook `ViewRootImpl.setView`，在 QuickSDK 添加
`FLAG_DIM_BEHIND | FLAG_NOT_FOCUSABLE` 的窗口时把它改成 `FLAG_NOT_TOUCHABLE`
（不移除，避免 SDK 引用悬空）。WMS 确实接受了：

```
fl=DIM_BEHIND NOT_FOCUSABLE NOT_TOUCHABLE FULLSCREEN SPLIT_TOUCH HARDWARE_ACCELERATED
```

但 `Cocos2dxGLSurfaceView.onTouchEvent` 依旧零调用。`dumpsys input` 显示：

```
FocusedApplications: ... ProjectTK      FocusedWindows: ... ProjectTK
FocusRequests:       ... result='OK'
TouchStates: <no displays touched>      ← 触摸事件根本没形成 touch state
```

所以焦点和遮罩都不再是原因，剩下的可能集中在**触摸注入路径**本身：

- `input keyevent` 有效（`VOLUME_DOWN` 有反应）、`cmd statusbar` 有效，
  但这些**不走触摸注入**，所以不能证明触摸通道正常。
- `input tap` 退出码 0，`/dev/input` 有 12 个设备、`getevent -pl` 有 22 个
  `ABS_MT_POSITION` 特性 —— 设备侧看着正常。

下一步（按成本）：
1. `adb shell input -d 0 tap 540 1600`（显式指定 display）和
   `input swipe`，排除 display id 问题；
2. 用 `sendevent` 直接写触摸设备（绕开 `InputManager.injectInputEvent`），
   区分「注入 API 坏」与「设备驱动坏」；
3. 杀掉 emulator 进程重启（不是 `adb reboot`），它是目前唯一还没试过的复位手段。

### 跟进 2：三种注入方式 + emulator 进程级重启，全部无效
```
input -d 0 tap 540 1600          -> 无触摸
input touchscreen swipe ...      -> 无触摸
input swipe 540 1600 540 1500 300 -> 无触摸
```
`adb emu kill` 后重新拉起 emulator（不是 `adb reboot`）再走
`tools/restart_env.sh`，`Cocos2dxGLSurfaceView.onTouchEvent` 依旧零调用。
所以既不是模拟器运行状态，也不是注入 API 的 display/参数问题。

`dumpsys input` 的 window 列表（同一 display 内，索引越大越靠下）：
```
[4] id=137 SubPanel:net.crimoon.pm.quickgame/ProjectTK
[5] id=125 net.crimoon.pm.quickgame/ProjectTK
[6] id=130 SurfaceView[net.crimoon.pm.quickgame/ProjectTK](BLAST)#0
```
层级合理，SubPanel 已被我们标成 NOT_TOUCHABLE（WMS 显示在 `fl=` 里），
但 `TouchStates` 始终是 `<no displays touched>` —— 触摸连 touch state 都没形成。

### 到目前为止已排除的原因
| 假设 | 排除依据 |
|---|---|
| 坐标点错 | 场景树算出按钮世界坐标后换算，仍然无效 |
| 屏幕熄屏 | `mWakefulness=Awake`，`screen_off_timeout=2147483647` |
| 分辨率变化 | `wm size` 仍是 1080x2340 |
| 客户端卡死 | EGL 60fps、心跳正常 |
| QuickSDK 遮罩 | 已改 `FLAG_NOT_TOUCHABLE`，WMS 接受，仍无效 |
| emulator 运行状态 | `adb emu kill` + 重启整个 emulator，仍无效 |
| 注入 API 用法 | `tap`/`-d 0 tap`/`touchscreen swipe`/`swipe` 四种都试过 |

### 下一个具体检查点
1. 把 `dumpsys input` 里 `SubPanel`（id=137）**整行**取全（含
   `touchableRegion=` 与 `inputConfig=`），确认 InputDispatcher 眼里它是否
   真的不可触摸；我们改的是 WMS 侧 `fl=`，两者不一定同步。
2. 用 `sendevent` 直接写触摸设备，完全绕开 `InputManager.injectInputEvent`：
   若这样能触发触摸，说明注入路径坏了；若也不能，则问题在 WFX/WMS 的
   touchable 计算。
3. 对照实验：全新安装未打补丁的原始 APK（`reverse/rxjlw_971_quickgame.apk`）
   点一下标题界面，确认触摸在该模拟器上对**任何**应用都正常 ——
   这一步能把「模拟器/镜像问题」和「我们这个补丁版的问题」彻底分开。

### 跟进 3：尝试绕开触摸直接调 native 回调（失败，但有新事实）

**事实 1：设计分辨率是 640x1223，不是 1280x720**
场景树里 `CCScene` 的 contentSize 是 `640x1223`：
```
0|tag=-1|world=0,0|640x1223|N7cocos2d7CCSceneE
1|tag=-1|world=0,0|640x1223|23TK_SceneLoginBackground
```
所以之前用「设计宽 1280 → 屏 1080，scale=0.84375」换算出来的坐标
（`640,1639 → 540,957`）**是错的**，正确 scale 是 `1080/640 = 1.6875`。
这条只影响坐标换算，不是触摸失效的主因（触摸在 view 层就没到）。

**事实 2：候选按钮回调名（`strings` 里形如 `onXxxClick(ed)` 的 selector）**
```
onGameStartClick   -> PM_NodeCrossFogExplore::onGameStartClick
onGusetLoginClicked-> TK_LayerFirstLogin::onGusetLoginClicked  @0x1d06a6c
onLoginCompleteClick-> PM_NodeSevenGrowUnit::onLoginCompleteClick
onLoginClicked / onLocalServerClick / onAnotherServerClick / onEnterClick ...
```
注意 `onGameStartClick` 属于迷雾探索节点，**不是**登录/选服按钮；
`TK_SceneServerList` 的按钮走 `onResolveCCBCCMenuItemSelector` /
`onResolveCCBCCControlSelector` 分发，没有独立的 `onXxxClick` 符号。

**事实 3：直接调 `TK_LayerFirstLogin::onGusetLoginClicked` 会崩**
`tools/frida_tap_native.py guest_login` →
`access violation accessing 0xd0`。receiver 取的是
`*(TK_SDKManager+0x18)`（同一个 layer `onLoginWithPath` 用的那个），
说明该 handler 读的是 `this` 里某个尚未初始化的成员（偏移 0xd0 链路），
必须在真正的登录层初始化完成后再调，不能凭空触发。

## #27：重大纠正 —— 触摸从来没有坏过

上一节（#26 及其跟进 1/2/3）关于「触摸注入失效」的全部结论**是错的**，
是我们自己的探针造成的假象。证据：

```
# 1) 别的应用能正常点
打开 Settings，uiautomator 拿到 "Network & internet" bounds=[198,860][651,934]
-> input tap 424 897 -> 页面真的跳到了 Internet
# 2) 游戏自己也能正常点，只要 frida 不装 hook
frida attach 一个空脚本（只有 send，没有任何 Interceptor/implementation）
-> input tap 562,1917 + 539,1917 -> srv.log 立刻多出 8 条日志
   包括 [http] POST /v2/users/checkVersion
```

**假象的来源**：所有「触摸没到」的判定都用了 `probe_gl.py`，它 hook 了
`org.cocos2dx.lib.Cocos2dxGLSurfaceView.onTouchEvent` 并把
`m.call(this, ...arguments)` 当作转发。这个 hook 本身就吞掉了事件，
于是无论怎么点都「零调用」，我们据此一路去查遮罩、注入方式、emulator
重启 —— 全都在追一个不存在的问题。

**被牵连的结论**：
- 「QuickSDK 遮罩吃掉触摸」：遮罩窗口确实存在（`DIM_BEHIND NOT_FOCUSABLE
  FULLSCREEN`），但它不是触摸失效的原因。`frida_forge_sdk.py` 里把它改成
  `FLAG_NOT_TOUCHABLE` 的改动**已撤回**（hook `ViewRootImpl.setView` 也一并移除）。
- 「三种注入方式无效」「emulator 重启无效」：都是在带 hook 的探针下测的，无效结论。

**当前真实状态**：
- 点击有效；`frida_forge_sdk.py` 的 QGManager hook 不影响触摸。
- 客户端停在 `PM_LayerCampaign`（实验室）。点击 `540,1300` 之类既不产生
  `cs_*` 命令、也不改变场景（`frida_dump_scene.py` 前后一致），说明点在了
  非交互区域 —— 是**坐标不对**，不是点击不生效。
- 坐标系仍未解开：`CCScene` 的 contentSize 是 `640x1223`，但按钮世界坐标
  累加出来是 `640,1639` / `910,1773`，超出 scene 高度，说明内容层有自己的
  设计尺寸，按 640x1223 或 1280x2200 直接换算都不对。

**下一步（唯一的正解）**：用引擎自己的转换函数，不再手算 scale
```
cocos2d::CCDirector::convertToUI(CCPoint const&) @0x1f35a44
cocos2d::CCNode::convertToWorldSpaceAR(CCPoint const&) @0x1f2ca84
```
先反汇编这两个确认 `CCPoint`（8 字节）的返回约定（寄存器还是 sret），
然后在 `frida_dump_scene.py` 里对每个 `CCMenuItemImage` 输出
「屏幕坐标 + 尺寸」，点击就变成查表而不是猜。

**教训**：探针必须可证伪。以后判断「事件有没有到达」时，
探针只许读（`onEnter` 里 `send`），不许改转发 —— 要改就必须同时跑一个
「不装任何 hook」的对照实验，就像这次用空脚本做的那样。

### convertToUI 方案：已实现，但返回值还不对
写了临时脚本（未入库）对每个 `CCMenuItemImage` 调：
```
CCNode::convertToWorldSpaceAR(CCPoint const&)  @0x1f2ca84   x0=this, x1=&p, 结果在 x0
CCDirector::convertToUI(CCPoint const&)        @0x1f35a44
```
返回约定确认过了：两条路径都以 `mov x0, x22` / `mov x0, x13` 之类把 8 字节的
`CCPoint` 打包进 `x0` 返回，**不是 sret**，所以 `NativeFunction(..., 'uint64', ...)`
的调用形式是对的。

但实测拿到的值是 `236233670262784`（= `0xD6D000000000`）这类地址样数字，
不是合理的坐标。两个可疑点：
1. `Memory.alloc(8)` 传进去的 `CCPoint` 是否被引擎当成有效引用（可能需要
   节点 transform 已 `update`，或在渲染线程外调用导致脏读）；
2. frida 对 `uint64` 返回值的处理（`Int64.and(0xFFFFFFFF).toNumber()` 再
   `Float32Array` 重解释）是否在我们这一步丢了数据。

下一步：先只用 `toWorldAR` 单步验证（打印原始 `x0` 与拆解结果），
确认单步正确后再串 `convertToUI`；必要时改成在 `send` 里直接回传两个
`u32` 而不是在 JS 里做 Float32 重解释。

## #28：绕开坐标 —— 直接激活菜单项（可行）

坐标路线反复失败（`convertToUI` 返回地址样数字），改走引擎自己的点击路径：
`cocos2d::CCMenuItem::activate @0x1f560cc` —— 真实点击最终调用的就是它，
它内部会 `m_pfnSelector` 回调，完全不需要坐标。

`tools/frida_activate_menu.py` 遍历场景树收集所有 `CCMenuItem*`，逐个
`activate()`，每次比较场景类名是否变化。实测（`PM_LayerCampaign`，24 个 item）：

```
#0..#3  4x4 尺寸 -> activate 抛异常（abort / access violation 0x3d0）
        → 这些是无内容的占位项，跳过即可
#4..#10 正常执行，场景不变
```

**关键证据**：整轮激活后服务端出现了一条新命令
```
[net] session N cmd=0x3fc6
```
说明 `activate()` 确实把点击送到了业务逻辑里 —— 这条路是通的，
只是还需要挑对 item（以及可能要先关掉实验室的对话态）。

下一步：
1. 只激活「大尺寸」item（`188x70` / `208x64` / `135x139`），一个一个来，
   每次 `activate` 后同时看 `srv.log` 的新命令与场景类名；
2. 把 `0x3fc6` 在 `protocol.yaml` 里的归属查出来，判断它属于哪条业务链
   （实验室对话 / 选精灵 / 进城）；
3. 若单独激活某个 item 能触发 `cs_role_select_ger (0x27c6)`，就说明之前的
   「卡在实验室」只是没点对按钮，之后再顺着加载链验证进主城。

### #28 续：逐个激活大 item 与 enterSelect
- 逐个 `activate` 大尺寸项（#5 `188x70`、#12 `208x64`、#10/#11 `135x139`、#14
  `188x70`）：全部执行成功，但**场景不变、`srv.log` 无新命令**。
  说明这些 item 的 selector 在当前「实验室对话态」下不产生协议行为
  （之前整轮扫描时出现过一次 `0x3fc6`，对应 `cs_xbattle_rank`，
  属于 `PM_CampaignManager` 的战役排行，不是选精灵）。
- 场景树里 `PM_LayerCampaign` 是 `CCScene` 的**唯一子节点**，
  可以直接作为 this 传给它的方法：
  ```
  PM_LayerCampaign::enterSelect()            @0x13d9ec8  (无参)
  PM_LayerCampaign::conversationOver(CCObject*) @0x13d4bc0
  ```
  `enterSelect(layer)` 调用成功、客户端不崩，但同样不发命令 ——
  它只是把 UI 切到选精灵界面，真正触发 `cs_role_select_ger (0x27c6)`
  还需要选中具体精灵并确认。

### 下一轮起点
1. 调 `enterSelect()` 之后**立刻 dump 场景树**，确认是否出现了新的选精灵层
   （找 `CCMenuItemImage` 或 `TK_NodeGerUnit` 之类），再对那里的 item 逐个
   `activate` —— 这次有明确的目标命令 `0x27c6` 可以对照。
2. 若 `enterSelect()` 后场景没变，说明实验室仍卡在某个前置条件
   （对话未结束 / 引导步骤未推进），此时改调 `conversationOver(nullptr)`
   或 `endEvent1..4`，逐个试并观察场景。
3. 注意：`activate` 那 4 个 `4x4` item 会让进程 abort（`access violation
   0x3d0`），任何批量扫描都必须先把它们过滤掉，否则客户端会被打死。

## #29：`cs_trSpecial_info (0x3b61)` 缺 PM_RewardInfo 的 count

### 反汇编依据
```
PM_TrainerData::sc_trSpecial_info @0x1c0fa44
  ReadUINT16                          -> this+0xdc
  ReadUINT32                          -> this+0xd8
  PM_RewardInfo::create(SerBuffer*)   <- 无条件调用
PM_RewardInfo::create @0x11e9ce0
  new(0x40) 后调 PM_RewardInfo::Read
PM_RewardInfo::Read @0x11e9adc
  ReadUINT32(&count)                  <- 第一个字段
  ... 把 count 交给一个 setter（vtable+0x48），count==0 时不再循环读
```
协议表原来只声明 `['ReadUINT16', 'ReadUINT32']`，于是回包只有 6 字节，
`PM_RewardInfo::Read` 的那个 `ReadUINT32` 就读到了缓冲区之外。

### 修复与验证
`protocol.yaml` 补成 `['ReadUINT16', 'ReadUINT32', 'ReadUINT32']`，
重新生成后 handler 写 3 个字段（2+4+4 = 10B）。重启服务端后：
```
[net] session 1 cmd=0x3b61 in=0B -> out=10B      （旧会话仍是 out=6B）
```
`self-test` / `ctest` 全绿。

**但客户端仍然停在 `TK_SceneServerList`**，没有因为这条补全而推进到选精灵。
说明实验室那一步的阻塞不是 `trSpecial_info` 的数据缺失。

## #30：坐标转换的返回约定搞对了，但仍拿不到按钮位置

### 修正：这两个函数返回指针，不是打包的 CCPoint
```
CCNode::convertToWorldSpaceAR @0x1f2ca84   结尾 mov x0, x22
CCDirector::convertToUI       @0x1f35a44   结尾 mov x0, x13/x16/x1
```
`x22` 等是**栈上临时 CCPoint 的地址**，所以必须按 `pointer` 接收再 `readFloat`：

```js
const toWorldAR = new NativeFunction(addr, 'pointer', ['pointer','pointer']);
const p = toWorldAR(node, zeroPoint);
x = p.readFloat(); y = p.add(4).readFloat();
```
之前用 `'uint64'` 接收，拿到的是 `0x6fa6c245c0` 这种指针值（当时误以为
是「地址样垃圾」），再用 `Float32Array` 重解释自然全是错的。

### 验证结果
对 `CCScene` 的第一个子节点（`PM_LayerCampaign`）：
```
world=(0.0, 0.0)   ui=(0.0, 0.0)   size=640x1223
```
—— 转换链路本身是对的。

### 但 MenuItem 拿不到位置
对 24 个 `CCMenuItemImage` 逐个转换，`world`/`ui` **全是 (0,0)**，
即便先调 `CCNode::updateTransform @0x1f29c58` 强制刷新也一样。
原因：这些 item 不在可见渲染路径上（实验室层当前状态不可交互），
它们的 `m_sTransform` 从未被 visit 更新过，
`convertToWorldSpaceAR` 于是退化成 identity。

而直接读 `m_obPosition` 并沿父链累加（`frida_dump_scene.py` 的 `world=` 列）
能拿到 `640,1639` / `910,1773` 这类真实数值 —— 说明**item 自身 position 是 0，
偏移全在父节点上**，且累加结果是可信的，只是还不知道怎么映射到 1080x2340。

### 下一轮
1. 把 `world=` 累加值与 `640x1223` 的关系搞清楚：打印每层父节点的
   `position` / `scaleX/Y` / `anchorPoint`，找出 1639 这个数是怎么来的
   （怀疑某一层 `CCLayer` 自身有 position 或 scale 偏移）。
2. 或者更直接：先让实验室层变成可交互状态（`enterSelect()` 后 dump），
   再对那时**可见**的 item 调 `convertToWorldSpaceAR` —— 可见节点的
   transform 是有效的，坐标就能一次算准。

## #31：方案 2 无效，方案 1 揭示了真相 —— 按钮根本不在可视区域

### 方案 2（enterSelect 后取可见节点坐标）：无效
`PM_LayerCampaign::enterSelect()` 调用成功，但场景树不变
（仍是 `CCScene / PM_LayerCampaign / CCLayer`），24 个 `CCMenuItemImage`
的 `convertToWorldSpaceAR` 依旧全部返回 (0,0) —— 它们的 transform 仍然
没被 visit 过，说明 `enterSelect()` 并没有让这一层变成可见可交互。

### 方案 1（读父链 position 累加）：解开了 1639 的来历
对第一个 `size>100` 的 `CCMenuItemImage` 逐层向上打印
`m_obPosition`（`this+0x2c`，`getPosition` 就是 `add x0,x0,#0x2c`）：

```
0 CCMenuItemImage pos=0,0
1 CCMenu         pos=0,0
2 CCNode         pos=0,-27
3 CCNode         pos=320,444
4 CCNode         pos=320,1222
5 CCLayer        pos=0,0
6 PM_LayerCampaign pos=0,0
7 CCScene        pos=0,0
```
累加 y = `-27 + 444 + 1222 = 1639`，与 `frida_dump_scene.py` 的 `world=` 列完全一致
—— **累加逻辑是对的，1639 来自 #2/#3/#4 三层**。

但 scene 的 contentSize 是 `640x1223`，所以按两种常见换算都落在屏幕外：
```
screen_y = (1223 - 1639) * (1080/640) = -701      (cocos y 向上)
screen_y =        1639  * (1080/640) =  2766      (y 向下)
```
用前者筛选「可见的 MenuItem」（`x` 在 ±宽、`y` 在 ±高 之内）得到 **0 个**。
也就是说：**这个实验室层里的所有菜单项都在可视区域之外**，
这正好解释了为什么它们的 transform 从未更新、为什么点哪都不生效。

### 结论
坐标路线到此为止 —— 不是算不出来，而是这些按钮当前**不在屏幕上**。
客户端停在 `PM_LayerCampaign` 时，屏幕上显示的应该只是背景/剧情，
可以点的元素还没被创建或不在视口内。

下一轮建议换方向（按性价比）：
1. **从协议侧找出「进入选精灵」的触发**：历史上的 `cs_role_select_ger (0x27c6)`
   都是在真正的选精灵界面发出的，而不是实验室。找 `PM_LayerCampaign`
   之外创建该界面的入口（如 `createSlectGer` / `initSelectGer` 的调用者），
   或看服务端哪条回包会让客户端切场景。
2. **接受现状做验收**：已打通的部分（HTTP 全链 + TCP 登录链 + 220 条加载命令
   + UID:0 修复）本身是可交付的成果，可以把它们固化成回归测试
   （`vertical_slice.py` 扩展覆盖 `cs_role_info` / `cs_ger_info` /
   `cs_ger_pos_list` / `cs_mirage_gerlist`），而不是继续在 UI 上耗。

## #32：选精灵的入口找到了，但直接调用不划算

`PM_LayerSelectGerConfirm`（选精灵确认弹窗，历史上点「确定」后发出
`cs_role_select_ger (0x27c6)` 的就是它）：
```
PM_LayerSelectGerConfirm::create(unsigned short)          @0x17e5088 附近
PM_LayerSelectGerConfirm::init(unsigned short)             @0x17e5060
PM_LayerSelectGerConfirm::onConfirmClicked(CCObject*)      @0x17e4dd4
PM_LayerSelectGerConfirm::onCancelClicked(CCObject*)
```
反汇编 `onConfirmClicked`：
```
17e4dec: blr x2        ; 虚调用
17e4e38: bl __dynamic_cast
17e4e4c: blr x1        ; 再一次虚调用
```
它没有直接调用任何 `send/xxx` 函数，而是 `dynamic_cast` 出某个对象后再走
虚函数 —— 也就是说它完全依赖该层被 `create()`/`init()` 正常构造过
（`m_pfnSelector`、CCB 成员变量、父层引用都要就绪）。凭空 `new` 一个出来
再调 `onConfirmClicked` 大概率像之前 `onGusetLoginClicked` 那样崩在
未初始化成员上（那次是 `access violation accessing 0xd0`）。

**结论**：协议侧「让客户端自己进入选精灵」仍然没有找到干净的触发点。
要继续只能走 UI（而这些按钮不在视口内，见 #31），或者去读懂
`PM_LayerCampaign` 的状态机（它的 `initSelectGer`/`enterSelect` 为什么
不改变可见层）。这两条都比继续硬调 native 更贵。

## 本轮可交付的部分（已完成）
`tools/vertical_slice.py` 从 13 项扩到 **15 项**，新增两条回归断言，
覆盖前几轮修好的两个命令：
```
[PASS] cs_ger_pos_list (flag + fielded ger + icons) — flag=1 uid=14 pos=1 tag=0 icons=0
[PASS] cs_mirage_gerlist (u16 count only)           — count=0
```
这样 `0x28ab` 的 17 字节布局和 `0x4dbd` 的「必须回 u16 count」都不会再被
无意改坏（后者正是 121 次 UID:0 的根因）。

## #33：真服注册已关闭 —— 抓包对照方案的前提被卡住

恢复了真实网络（删掉 iptables DNAT、DNS 正常、QuickSDK 域名解析到真服）
之后，客户端的 QuickSDK 登录框终于正常初始化并弹出，说明之前所有
「SDK 未初始化 / 请先初始化」的根因就是**本地网络被我们劫持**，不是 SDK 本身。

登录框是标准的账号密码界面（`qg_ed_account` / `qg_ed_password` /
`qg_btn_login`），点「没有账号?去注册」进入 `qg_register` 表单：
```
账号（4-20位，数字，字母）
密码（6-20位，数字，字母）
[ ] qg_regist_agreement_check      协议勾选框
[下一步] qg_register
```
**没有图形验证码**，表单一填就能提交（`checked=true` 已确认能勾上）。

提交后真服返回：
```json
{"result":false,"data":[],
 "error":{"id":40049,"message":"游戏已关闭注册功能，详情请咨询客服。"}}
```

### 结论
- **无法通过注册新账号来抓真服会话**。「抓真服包做对照」这条路只有在
  **已有一个能登录的老账号**时才可行（方案 1 的前提）。
- 顺带确认了两件有用的事：
  1. QuickSDK 的初始化失败，一直是我们把它的域名指向本机 mock 造成的
     （`iptables DNAT 80 -> 127.0.0.1:12380`）。放开网络后 SDK 立刻正常。
  2. SDK 的模拟器检测返回 `getIsEumlator: 0`，没有拦截我们。

### 对路线的影响
这个游戏对外已经关掉注册，意味着「原版客户端 + 真服」这条路对本项目
基本关闭 —— 自建 server 是它唯一还能跑起来的方式，这反过来印证了项目的
方向，但也意味着**没有真服包可对拍**，只能靠反汇编逐条推。

因此方案排序要更新：
1. **有老账号** → 立刻抓包对照（一条命令 1 分钟，最高效）；
2. **没有老账号** → 继续反汇编补协议（现成方法论 + 15 项回归测试兜底），
   或考虑降级目标（把已打通的链路作为交付，而不是「进主城」）。

## #34：走 patch 路线（B）的起点与第一个阻塞

### 摸到的两个入口
```
主城场景:     TK_SceneMain::scene()                       @0x1e50488
              TK_SceneMain::scene(bool)                   @0x1e5039c
              TK_SceneMain::create(CCScene*, bool)        @0x1e502e4
实验室层创建: PM_LayerCampaign::create()                   @0x13d9efc
              ↑ 唯一静态调用点 0x11f989c，位于
                PM_CampaignInterface::createFunctionDialog()
              PM_CampaignInterface::onLoadingScene() @0x11f98a0 会调
                PM_CampaignManager::cs_xbattle_info()
```
`createFunctionDialog` 本身没有静态调用者 —— 它是通过接口/vtable 被调的，
所以「改调用点」这条路只能靠运行时断点定位。

### 运行时直接切主城：崩在 0xd0
```js
new NativeFunction(base.add(0x1e50488), 'pointer', [])()   // TK_SceneMain::scene()
-> access violation accessing 0xd0
before/after scene 都是 TK_SceneLoginBackground
```
注意那个偏移：**`0xd0` 和之前 `TK_LayerFirstLogin::onGusetLoginClicked` 崩的是同一个**
（见 #28 续）。说明这些界面方法都会读某个全局 manager 的 0xd0 成员，
而当前进程里它没初始化 —— 这一轮客户端连的是**真服**（为了试注册，DNAT 被撤掉了），
没有登录态，所以任何场景切换都必然崩。

### 结论 / 下一步
1. 先恢复 mock 链路（DNAT 已加回 `80 -> 127.0.0.1:12380`）并用
   `tools/frida_forge_sdk.py` 建立完整登录态，让客户端真正走到
   `PM_LayerCampaign`，再试 `TK_SceneMain::scene()` —— 那时 0xd0 指向的
   manager 应该已经初始化。
2. 如果那时仍然崩，说明 0xd0 那个成员需要别的初始化路径，
   就在 `scene()` 入口下断点、读 x0/成员，反查是谁写它。
3. 永久 patch 的落点有两个候选：
   - 把 `PM_CampaignInterface::createFunctionDialog()` 的 tail call
     （`0x11f989c: b 0x13d9efc`）改成 `b 0x1e50488`（切主城）——
     两者都是无参调用、Tail call，改 4 字节即可；
   - 或者运行时只在启动后调用一次 `scene()`，不改 so（先用 frida 验证行为）。

## #35：B 路线的真实难度（比预估高）

### 试过的两种「绕过交互」手段都失败
1. **网格扫描找按钮**：以 150px 间隔扫 `x=120..960 / y=1500..2250`，
   用「srv.log 新增行数」判定命中。三次"命中"全部是心跳（`0x271d`）和
   阿里日志上报（`/logstores/...` 常驻重试）造成的**假阳性**，
   实际上没有任何一次点击产生业务命令。
2. **`CCMenuItem::activate` 扫荡**：`TK_SceneRoleCreate` 只有 4 个 item，
   逐个 activate 之后没有业务命令、场景也不变（在 `PM_LayerCampaign`
   那层至少还触发过一次 `0x3fc6`，这层连这个都没有）。

### 客户端当前停在 `TK_SceneRoleCreate`
`frida_dump_scene.py` 显示 `18TK_SceneRoleCreate`，`srv.log` 里该会话只有心跳。
之前 `clean round` 能产生 `cs_account_create (0x2713)` / `cs_role_info (0x2775)`，
但点击「选精灵 + 确定」后**并没有**发出 `cs_role_select_ger (0x27c6)`，
所以客户端一直留在创建角色场景。

### `TK_SceneMain::scene()` 仍然崩
在 RoleCreate 场景下调用：`access violation accessing 0xffffffff800003f0`；
在 LoginBackground 场景下调用：`access violation accessing 0xd0`。
两次崩的地址不同、都不是有效指针 —— 说明 `scene()` 依赖一串按顺序初始化的
单例，我们跳步调用拿到的是未初始化内存。

### 对 B 路线的修正评估
「改 4 字节 tail call 跳主城」这个想法**过于乐观**。真实约束是：
主城场景需要 `TK_RoleData` / `PM_*Manager` 等一串对象处于已初始化状态，
而这些对象是在**正常流程**（登录 → 选角色 → 加载链）里逐个建起来的。
跳过任何一步，后面的 `scene()` 就崩在某个未初始化成员上。

所以 B 路线的前提是：**先让客户端把正常流程走完**（也就是解决「点不动」），
否则 patch 主城入口也没有可依附的状态。

下一步只剩两个选择：
1. 读 `TK_SceneRoleCreate` 的状态机，找到它「完成创建」的判定条件
   （大概率是某条服务端回包或某个 flag），把条件补上让客户端自己前进 ——
   这实际上又回到 A（补协议）；
2. 接受现状：把「登录 + 角色数据 + 220 条加载命令」作为交付冻结，
   主城不再作为目标。

## #36：`cs_trSpecial_info` 非零值尝试失败，但发现了「列表未布局」这条硬线索

### 尝试
按字段语义推断，把 `cs_trSpecial_info (0x3b61)` 从「全零」改成
`u16 1 + u32 5020 + u32 0`（一个可选初始精灵 + 类型 id + 空奖励表），
怀疑那两个字段（`sc_trSpecial_info` 的 `this+0xdc` / `this+0xd8`）就是
「可选精灵数 / 精灵类型」，回 0 导致选精灵列表为空。

结果：`3b61 -> out=10B` 已生效，但那一轮**仍然没有** `cs_role_select_ger`，
客户端依旧停在 `TK_SceneServerList`。所以这两个字段不是选精灵列表的数据源。
（改动保留在 `World::OnTrSpecialInfo`，因为它有反汇编依据、且回的是合理值。）

### 但有价值得多的发现：`TK_SceneRoleCreate` 的精灵列表**没有布局**
dump 该场景的节点世界坐标：
```
d2  CCLayer        world=0,0        size=640x1222
d5  CCSprite       world=-130,684   size=712x536
d5  CCSprite       world=722,684    size=712x536
d4  CCSprite       world=781,865    size=128x256    ← 连续 7 个完全相同的坐标
d4  CCSprite       world=781,865    size=128x256
   ... (共 7 个)
```
7 个精灵项**全部堆在同一个坐标** `781,865`。这不是「按钮在视口外」，
而是 `CCTableView` 的 cell 从未执行布局 —— 也就是列表数据源是空的。
这解释了为什么 `activate` 和任何坐标点击都无效：**屏幕上根本没有排布好的可点元素**。

### 下一步（目前最系统的一种做法）
不要再去猜「哪条命令缺字段」，改成让客户端自己告诉我们：
1. hook `SerBuffer::ReadUINT8/16/32/64`（`0x1128d48/0x1128d84/0x1128ee0/0x1128f40`），
   在 dispatch 时把「当前正在处理的 cmd」记到全局，然后记录每条 cmd 的
   **完整读取序列**；
2. 对照反汇编：如果某条命令的读取序列在某个 `Read*` 之后突然停止
   （本应继续读），就说明是我们的回包在那里读到了空缓冲区 ——
   这条命令就是要补的目标；
3. 拿 `TK_SceneRoleCreate` 的初始化路径做验证：反汇编它的 `init`/`onEnter`，
   看它从哪个 manager 取列表，再把那个 manager 的 `sc_*` 找出来。

## #37：短读探针 0 命中 —— 问题不是「字段缺失」，而是「语义值是 0」

### 探针实现与结果
`SerBuffer::ReadUINT16 @0x1128d84` 的边界计算（公开的读序）：
```
ldr x4, [x0, #0x8]     ; data
ldr x2, [x0, #0x10]    ; end
ldr w3, [x0, #0x20]    ; offset
sub x2, x2, x4
sub x2, x2, x3         ; remaining = (end-data) - offset
cmp x2, #0x1
b.ls 0x1128de4         ; 不足 -> 安全分支（静默读到 0，不崩）
```
`tools/frida_short_reads.py` 用同样的三个偏移（+0x8/+0x10/+0x20）挂在
`ReadUINT8/UINT16/UINT32/UINT64`（`0x1128d48/84/ee0/f40`）上，
当 `remaining < size` 时报告 `total/remaining/need`，可拿 `total`
直接对 `srv.log` 的 `out=NB`。

**跑完一整轮真客户端，0 次命中。**

### 这说明什么（很重要）
1. `protocol.yaml` 的 `response_fields` 是**完整的** —— 回包长度与客户端要读的
   字段数量是匹配的，不存在「读越界 / 少字段」。之前 0x4dbd、0x3b61 那种
   问题已经修干净了。
2. 所以 `TK_SceneRoleCreate` 里 7 个精灵 cell 全堆在一个坐标，**不是**因为
   回包短了，而是因为**回包的语义值是 0**：客户端读到 `count = 0` / `flag = 0`
   就走了「空列表」分支，UI 自然不会布局。
3. 结论修正：继续找「缺字段」是白费力气，要找的是「**哪些 0 应该非 0**」。

### 下一步：从 RoleCreate 的列表填充反推
1. 反汇编 `TK_SceneRoleCreate` 的 `init` / `onEnter` / 任何 `initSelect*`，
   看它把哪个 manager 的数据灌进 `CCTableView`；
2. 找到那个 manager 的 `sc_*` handler，看它从回包里读的哪个字段决定 list 长度；
3. 那条命令就是需要回非 0 的目标（当前最可疑的仍是
   `cs_trSpecial_info (0x3b61)` 的两个字段，但上一轮给了 1/5020 也没生效，
   说明数据源在别处 —— 也可能是 `cs_mirage_gerlist (0x4dbd)` 之外的
   某个 `*_gerlist`）。

## #38：找到发送 `27c6` 的确切入口 —— `TK_SceneRoleCreate::cs_role_select_ger()`

### 从点击回调一路追到发送点
```
TK_SceneRoleCreate::init @0x1e57a08
  -> TK_ServerList::getInstance()
  -> randomName()
  -> TK_NodeRoleShow::createRole(int, int)      ; 建 7 个精灵
       -> TK_NodeRoleShow::initRole(int, int)   ; 只做 CCB + spine，纯本地资源
```
所以那 7 个精灵**不依赖服务端数据**，它们的静态 `position` 全为 0 也可能是
正常的（选择器用 action 动态定位，`onFlipLeft`/`onFlipRight`/`swap` 都在）。

真正的发送点在场景自己身上：
```
1e56c2c: bl  SerBuffer::WriteBegin()
1e56c38: bl  SerBuffer::WriteUINT8(0)          ; flag
1e56c40: mov w1, #0x27c6
1e56c44: bl  SerBuffer::WriteUINT16(0x27c6)    ; cmd
                                  ↓
        TK_SceneRoleCreate::cs_role_select_ger()  @0x1e56bb0
```
同一个场景里另外两个发送点：`0x1e563fc` 发 `2720`、`0x1e56578` 发 `2713`。
全工程只有三处 `mov w1, #0x27c6`（`0x13d83dc`、`0x17e8d64`、`0x1e56c40`），
`0x1e56c40` 就是角色创建场景这一处。

### 调用结果：当时场景不对
`#38` 这次调用时 `CCScene` 的唯一子节点是 `PM_LayerCampaign`（不是
`RoleCreate`），脚本报 `RoleCreate not found`，自然没有命令发出。
**这不是失败，是时机问题** —— 客户端每轮停在哪个场景并不稳定
（有时 `TK_SceneServerList`、有时 `TK_SceneRoleCreate`、有时
`PM_LayerCampaign`）。

### 下一步（很明确）
把调用做成「等场景」而不是「立即调」：轮询 `CCScene` 的子节点类名，
一旦出现 `TK_SceneRoleCreate` 就调 `cs_role_select_ger()`（0x1e56bb0）。
如果它能发出 `27c6` 并被我们的服务端正常应答，就等于**绕过了整个
点不动的 UI**，直接推进到选精灵之后的加载链。

## #39：轮询调用 `cs_role_select_ger()` 也崩在未初始化的 manager

`tools/frida_poll_select_ger.py` 每 250ms 轮询 `CCScene` 的子节点，
一旦类名出现 `TK_SceneRoleCreate` 就调用 `0x1e56bb0`。两次结果：

| 调用时机 | 结果 |
|---|---|
| 检测到类名后**立即**调用 | `illegal instruction`（场景还在构造函数里） |
| 检测到后**延迟 2 秒**调用 | `access violation accessing 0xffffffff800003d0` |

注意 `0x3d0` 这个偏移：和 `PM_LayerSelectGerConfirm::onConfirmClicked` 崩的是
**同一个**；而 `TK_SceneMain::scene()` 崩在 `0xd0`（见 #34/#35）。
三个不同的界面方法，崩在三个"未初始化单例成员"上，指向同一件事：

> 客户端停在 `TK_SceneRoleCreate` 时，场景对象虽然被创建、类名也能读到，
> 但它依赖的那串 manager/单例并没有按正常流程初始化。
> 任何"跳步调用界面方法"的做法都会踩到某个空成员。

### 这条「绕过 UI 直接调 native」的路到此基本堵死
已经试过并失败的四种方式：
1. `CCMenuItem::activate` 扫荡（RoleCreate 只有 4 个 item，无命令、无场景变化）；
2. 网格 `input tap` 扫描（三次"命中"全是心跳/日志上报假阳性）；
3A. 直接调 `TK_SceneMain::scene()`（崩 0xd0 / 0xffffffff800003f0）；
3B. 轮询到 RoleCreate 再调 `cs_role_select_ger()`（崩 0x3d0）。

共同原因：**这些方法都假设客户端已经正常走完流程**，而我们恰恰卡在流程里。

### 因此剩下唯一自洽的路线
让客户端**自己**走完流程，也就是回到「它为什么停在 RoleCreate」：

- 短读探针已证明 `response_fields` 完整（#37），问题不在字段数；
- 那 7 个精灵由 `TK_NodeRoleShow::initRole` 用本地 CCB + spine 创建（#38），
  不依赖服务端；
- 那么它停住的理由只可能是**某条回包的语义值**（`count`/`flag` 为 0）
  让客户端走了「空/未就绪」分支。

要定位具体是哪条，只剩两个可行的着力点：
1. **在 `TK_SceneRoleCreate::onEnter` 之后下断点**，观察它最后一帧读取的
   manager 字段（比如看 `[manager+X]` 是不是 0），顺藤摸到对应的 `sc_*`；
2. 或者接受现状：本项目已交付的部分（HTTP 全链、TCP 登录链、220 条加载
   命令、UID:0 修复、15 项回归测试）本身就是完整可验证的成果，
   「进主城」需要把 1354 条契约里的语义值逐个试对，工作量远超之前估计。

## #40：突破了 —— 成功把 `cs_role_select_ger` 送到服务端

### 关键发现：崩的不是发包逻辑，是前面那句提示
`TK_SceneRoleCreate::cs_role_select_ger @0x1e56bb0` 的开头是：
```
1e56bc0: bl TK_Message::sharedTK_Message()
1e56bc4: adrp x1, ...            ; 提示文案
1e56bc8: fmov s0, #5.0
1e56bd0: bl TK_Message::showMessage(char const*, float)   ← 依赖未初始化的 UI 单例
1e56bd4: ...                     ; 之后才是 new SerBuffer + WriteBegin/WriteUINT8/WriteUINT16(0x27c6)
```
所以之前 `access violation 0x3d0` 是**弹提示**崩的，不是发包崩的。
把两个 `showMessage`（`0x1d92ec8` 带 float、`0x1d930b4` 另一重载）
用 `Interceptor.replace` 换成空实现后：

```
disabled showMessage @0x1d92ec8
disabled showMessage @0x1d930b4
found TK_SceneRoleCreate at 0x70c104e4b0, waiting 2s
calling cs_role_select_ger()
cs_role_select_ger() returned
[net] cmd=0x27c6 in=2B
```

**`27c6` 成功发出并被服务端处理** —— 这是历史上第一次由我们主动触发
（而不是靠点到那个看不见的按钮）。`tools/frida_poll_select_ger.py` 已包含
这个做法：轮询场景 → 找到 `TK_SceneRoleCreate` → 延迟 2s → 禁用提示 → 调用。

### 顺带修正了 `cs_role_select_ger` 的 payload 语义
直接调发送函数时 payload 是 `0` 或 `2`（因为跳过了 UI 选中状态），
而真实点击时是 `1..N`。所以这个 u16 是**精灵索引**而不是 `type_id`：
```
[world] role_select_ger role=8 type=0 -> 1     ; 旧数据：收回 0
[world] role_select_ger role=4 type=2 -> 1     ; 收回索引 2
```
`World::OnRoleSelectGer` 现在把 `< 1000` 的值一律当索引，映射成默认初始精灵
`kStarterTypeId (5020)`：
```
[world] role_select_ger role=6 type=5020 -> 1  ; 修正后
```
（`type_id = 0` 的旧角色会让客户端认为「这个角色没有精灵」，直接退回选服并
重新走登录链 —— 上一轮那 4800 条命令的重连风暴就是这么来的。）

### 仍未解决：`27c6` 之后客户端不继续
修正 type_id 之后这一轮：`27c6` 成功、服务端返回 1，但**只有 6 条命令**，
客户端仍停在 `TK_SceneRoleCreate`，没有后续的 `cs_role_info (0x2775)` /
`cs_ger_info (0x28a1)`。

注意：之前那 4800 条命令**不是**正常加载链，是 `type_id=0` 导致的重连风暴。
所以「选精灵之后的加载链」实际上**还没有真正跑通过一次**。

下一步就集中在这一处：反汇编 `TK_SceneRoleCreate` 里
`cs_role_select_ger` 的**应答处理**（`sc_role_select_ger`），看它收到 `u8 1`
之后应该做什么动作 / 期待什么后续数据，再对照我们的回包。

### `sc_role_select_ger` 的真实逻辑（`0x1e56c94`）
```
ReadUINT8(&result)
result == 1 -> 0x1e56d34:
      TK_Message::showMessage(msg, 20.0)      ← 又一处提示
      TK_RoleData::getInstance()->cs_role_info()       -> 0x2775
      TK_GerManager::getInstance()->cs_ger_info()      -> 0x28a1
      TK_TeamData::getInstance()->cs_ger_pos_list()    -> 0x28ab
result == 2 / 3 / 4 -> 另外三个分支（0x1e56d88 / 0x1e56da0 / ...）
```
**所以客户端本来就会在 27c6 成功后自动发这三条命令** —— 我们不需要自己调，
这也解释了历史上的加载链是怎么起来的。

### 但它没走完：渲染线程崩了
这一轮 `27c6` 成功后只看到 6 条命令，随后客户端退回
`go to : TK_SceneServerList`，并产生了新 tombstone：
```
tombstone_30
#00 0x1ee2c84  libgame.so
#01 0x1ee2d08  libgame.so
#02 0x1f31b18  libgame.so
#03 0x1fa8ca8  libgame.so
#04 0x1f2e1a4  libgame.so
#05 0x1f743f0  libgame.so
#06 art_jni_trampoline+88
#07 org.cocos2dx.lib.Cocos2dxRenderer.onDrawFrame+80   ← 渲染线程
```
崩在**渲染线程**而不是我们调用的线程：发包确实成功了，但客户端随后要更新
这个场景的 UI，而 UI 本身是不完整的（我们从来没让它正常初始化过）。

### 结论：`27c6` 这一环已经打通，卡点回到「角色创建场景的 UI 为什么是残缺的」
现在的证据链很完整：
- 发包路径可用（禁用 `showMessage` 后 `cs_role_select_ger()` 正常返回）；
- 服务端逻辑正确（`type=5020` 落到 `role=6`）；
- 客户端应答处理也会正确触发 `cs_role_info`/`cs_ger_info`/`cs_ger_pos_list`；
- 但渲染线程紧接着崩，说明这个场景的节点树在此时是坏的。

也就是说：**问题不在协议，而在这个场景的创建过程被跳过/中断**。
下一步应该反汇编 `TK_SceneRoleCreate` 的构造链
（`create @?` → `init @0x1e57a08` → `onEnter @0x1e57bf4`），
确认正常流程里是谁把它 `replaceScene` 进来、以及在进来之前
必须完成哪些初始化 —— 而不是继续从协议侧找原因。

#### tombstone_30 的确切崩点
```
0x1ee2c84  ->  spine::SkeletonAnimation::~SkeletonAnimation
              （0x1ee2bb0 之后，内部 bl SkeletonRenderer::~SkeletonRenderer）
```
**是 spine 动画对象在析构时崩的**。结合同时出现的
`go to : TK_SceneServerList`，可以确定：客户端收到 27c6 应答后**切走了场景**
（销毁 RoleCreate），在销毁它的 spine 角色动画时踩到了不一致的状态。

最可能的诱因是我们把 `TK_Message::showMessage` 换成了空实现：
原逻辑里 `removeALLMessage()` + `showMessage(msg, 20.0)` 是配套的消息队列操作，
把它变 no-op 之后，`sc_role_select_ger` 后续的三个请求与场景切换就在
「消息系统还没走完」的状态下发生了。

所以下一次尝试应该**不要 replace showMessage**，而是让消息系统可用：
在调用 `cs_role_select_ger()` 之前先初始化 `TK_Message` 所需的 UI
（或者直接把 `sc_role_select_ger` 里那三个请求
`TK_RoleData::cs_role_info` / `TK_GerManager::cs_ger_info` /
`TK_TeamData::cs_ger_pos_list` 手动调一次，跳过整个应答处理）。

## #41：直接调发送函数，加载链起来了（且不崩）

`tools/frida_trigger_load.py` 只做一件事：拿到三个单例，然后直接调它们的
发送方法，完全不碰 `TK_Message` / UI：

```js
TK_RoleData::getInstance()  @0x1e38014  -> cs_role_info()     @0x1e2fad8
TK_GerManager::getInstance()@0x1ea4df0  -> cs_ger_info()      @0x1ea1994
TK_TeamData::getInstance()  @0x1e82538  -> cs_ger_pos_list()  @0x1e79dbc
```

实测（客户端停在 `TK_SceneRoleCreate`，登录态正常）：
```
TK_RoleData   = 0x70a0fd30c0
TK_GerManager = 0x71a0fb4f60
TK_TeamData   = 0x7090fda1d0
cs_role_info() sent / cs_ger_info() sent / cs_ger_pos_list() sent

[net] cmd=0x2775 in=0B -> out=188B      cs_role_info
[net] cmd=0x28a1 in=0B -> out=158B      cs_ger_info
[net] cmd=0x28ab in=0B -> out=17B       cs_ger_pos_list  ← 真回包（有精灵）
[net] cmd=0x27b1 in=0B -> out=7B        cs_role_teampktimes_info
[net] cmd=0x28cf in=1B -> out=61B
[net] cmd=0x28c4 in=6B -> out=1B
```
**这是「选精灵之后」的加载链第一次真正被驱动起来**，而且
`0x28ab` 回的是 17 字节（`World::OnGerPosList` 的有精灵分支），
说明前几轮那个修复在真实流程里生效了。

### 但没有切场景
链跑到 `0x28c4` 之后只剩心跳，场景仍是 `TK_SceneRoleCreate`
（`go to : TK_SceneServerList` 是更早那次的日志）。
好消息是**这一轮没有任何崩溃**（之前 replace showMessage 引发的 spine
析构崩溃不再出现，因为完全没走消息系统）。

### 下一步
加载链被驱动起来后场景没切换，说明**切场景的条件不在这 6 条命令里**。
两个方向：
1. 继续在 `TK_SceneRoleCreate` 里找「收到什么之后切场景」——比如
   `sc_role_info` / `sc_ger_info` 的回调里是否有 `replaceScene` 调用；
2. 或者接受「协议链已可编程驱动」这个能力，把它做成一个可重复的探针
   （给定客户端任一场景，可以手动触发任意 `cs_*`），用来逐条验证
   `protocol.yaml` 里的命令 —— 这比依赖 UI 稳得多。

## #42：切场景的触发命令是 `0x3b62`（trSpecial_info 的应答）

### `TK_SceneRoleCreate::onServerMsgRecv @0x1e56940` 的分发逻辑
```
ReadUINT16(&cmd)                        ; 从 SocketResponse 的数据里读命令号
cmd == 0x2721 (10017) -> 0x1e56b10      ; sc_rolename_check 的应答
cmd  < 0x2721         -> 0x1e56af4      ; 里面再比 0x2714
cmd == 0x3b62 (15202) -> 0x1e56a00      ; ★ trSpecial_info 的应答
cmd == 0x3b64 (15204) -> sc_trspecial_select(0x1e56758)
```
`0x3b62` 分支：
```
1e56a00: bl SocketClient::isAlive()
1e56a08: cbnz w0, 0x1e56b20
1e56b20:   SocketClient::getInstance()
1e56b2c:   SocketClient::unregisterResponseCallback(cmd, …)
           → 0x1e56a0c（两条路都汇合到这里）
1e56ac0: bl CCScene::create()
1e56acc: bl PM_LayerCampaign::createSlectGer()     ★ 建选精灵界面
1e56aec: bl CCDirector::replaceScene(…)            ★ 切场景
```

**这就是「客户端为什么停在角色创建场景」的答案**：
它一直在等 `0x3b62`。`cs_trSpecial_info (0x3b61)` 我们确实回了
（`out=10B`，应答命令号 0x3b62），但**场景没有切换** —— 说明这条应答
没有按预期送到 `TK_SceneRoleCreate::onServerMsgRecv`，或者它的
`ReadUINT16(&cmd)` 读到的不是 `0x3b62`。

### 两个最可能的原因（下一步验证）
1. **同一命令有多个监听者**：`0x3b61` 在 `protocol.yaml` 里 owner 是
   `PM_TrainerData`，但 `TK_SceneRoleCreate` 也在监听 `0x3b62`。如果
   `PM_TrainerData::sc_trSpecial_info` 先消费/中断了分发，场景这边就收不到。
2. **回包内容让客户端提前 return**：`sc_trSpecial_info` 读
   `u16 + u32 + PM_RewardInfo(count)`，我们回 `1 / 5020 / 0`；
   若它对这个组合有额外判断（例如要求数量在某个范围），就会走别的分支
   而不触发换场景。

验证手段：hook `TK_SceneRoleCreate::onServerMsgRecv @0x1e56940` 的入口，
把 `ReadUINT16` 读到的 cmd 打出来 —— 如果压根没看到 `0x3b62`，就是原因 1；
如果看到了但没切场景，就是原因 2（那时再读它后续的成员判断）。

## #43：闭环 —— `TK_SceneRoleCreate` 是一个从未初始化过的空壳

### 两次探针的结果
1. **`0x3b62` 从未进入 `onServerMsgRecv`**
   hook `0x1e56940` 入口 + `SerBuffer::ReadUINT16`，只在
   `onServerMsgRecv` 执行期间记录读到的 cmd。跑完一整轮（含
   `0x3b61 -> out=10B` 那条应答）：**一条 cmd 都没记录到**，
   连 `0x2721`/`0x2714` 都没有。
2. **场景的方法一个都没跑过**
   ```
   TK_SceneRoleCreate::onEnter          @0x1e57bf4   calls = 0
   TK_SceneRoleCreate::onServerMsgRecv  @0x1e56940   calls = 0
   TK_SceneRoleCreate::init             @0x1e57a08   calls = 0
   SocketClient::addResponseCallback    @0x112b2c0   calls = 0
   ```
   而与此同时，`frida_dump_scene.py` 能从 `CCScene` 的子节点读到
   `18TK_SceneRoleCreate` 这个类名 —— 对象是存在的。

### 这一个事实解释了之前所有的怪现象
| 现象 | 解释 |
|---|---|
| 7 个精灵全堆在同一个坐标 | `init` 没跑，`CCTableView` 从未布局 |
| 点哪儿都没反应（tap / activate 都无效） | 菜单项没绑定 selector（CCB 绑定在 `init` 里做） |
| `0x3b62` 到了客户端也不切场景 | `onEnter` 没跑，回调没注册，消息进不到这个场景 |
| 调 `cs_role_select_ger()` / `scene()` / `onConfirmClicked()` 都崩 | 成员全是未初始化内存（0xd0 / 0x3d0 那些偏移） |
| 客户端一直停在角色创建画面 | 它其实是一个**还没开始初始化的壳**，只是恰好被 `CCScene` 挂上了 |

### 所以真正的问题变成：正常流程里谁负责初始化这个场景？
不是协议问题，也不是坐标问题 —— 是**场景初始化被跳过**。
下一步要查的是：
1. 谁调用 `TK_SceneRoleCreate::create()`（或 `CCScene::create` + `addChild`），
   以及 `CCNode::onEnter` 的调用链为什么没有继续下去；
2. 客户端是否有「等某个条件才 commit 场景」的机制（比如 loading 完成回调、
   或者 `TK_SceneLoading` 的进度）；
3. 如果是 `replaceScene` 之后 `onEnter` 被延迟到下一帧而下一帧永远没来
   （渲染线程崩过一次），那就是**渲染/主循环层面**的问题，而不是协议层。

这是目前最可能的根因方向，也解释了为什么补协议/改坐标都没有效果。

### 探针的一个局限（重要，别踩重复坑）
这一轮 hook `CCNode::onEnter @0x1f2c740`（基类）时**零调用**，同时读到
`running scene = CCScene, children = 1`。但这**不能**证明场景没 onEnter 过：
探针是 `attach` 到**已经跑起来**的进程，而客户端启动早期的场景切换
（包括 splash → RoleCreate）都发生在 attach 之前。所以：

- `#43` 里「`TK_SceneRoleCreate::onEnter` calls = 0」这个结论，
  严格来说只说明**在探针挂上之后**没被调用 —— 场景可能在更早就已经
  初始化过了，也可能是空壳，需要换一种方式区分。
- 正确的验证方式：用 `device.spawn()` 从头启动，在 `resume` 之前就
  装好 hook（`tools/frida_forge_sdk.py` 已经是这个模式，可以复用），
  然后观察整轮启动里 `onEnter` / `init` / `onServerMsgRecv` 各被调了几次、
  分别在什么场景类上。

### 所以下一步（唯一还剩的干净验证）
写一个 spawn 版探针：`spawn` → 装 hook → `resume`，记录
`TK_SceneRoleCreate` 的 `create`/`init`/`onEnter`/`onServerMsgRecv`
以及 `CCNode::onEnter`（按类名去重）的调用序列。
- 如果 RoleCreate 的 `init`/`onEnter` 在启动早期跑过 → 那 #43 的结论
  要撤回，问题回到「回调为什么没收到 0x3b62」（比如注册被覆盖）；
- 如果从头到尾都没跑过 → #43 成立，继续查谁该初始化它。

## #44：spawn 版探针一锤定音 —— 场景树在渲染，但 onEnter 从未跑到 RoleCreate

### 探针（`tools/frida_spawn_probe.py`）
`spawn` → 装 hook → `resume`，同时挂 QuickSDK forge 和场景生命周期。
第一版因为 `Process.getModuleByName('libgame.so')` 在 spawn 早期会抛异常
（so 还没加载），改成轮询 `findModuleByName` 才对。

**第一次修正踩的坑**：`TK_SceneRoleCreate::create` 没有导出符号，
我猜的地址 `0x1e55c00` 是错的，已从探针里删掉（只有 `init @0x1e57a08`、
`onEnter @0x1e57bf4`、`onServerMsgRecv @0x1e56940` 是符号表里的真实地址）。

### 结果
`CCNode::onEnter @0x1f2c740` 按类名去重，从头记录到：
```
FIRST CCNode::onEnter <7CCSceneE>
FIRST CCNode::onEnter <13PM_LayerStart>
FIRST CCNode::onEnter <23TK_SceneLoginBackground>
FIRST CCNode::onEnter <7CCLayerE> / <6CCNodeE> / <8CCSpriteE> / <6CCMenuE>
FIRST CCNode::onEnter <15CCMenuItemImageE> / <N5spine17SkeletonAnimationE> ...
```
**`TK_SceneRoleCreate` 一次都没有**；它的 `init` / `onEnter` /
`onServerMsgRecv` 也全部为零调用。

所以 #43 的结论成立（不是探针挂晚了），而且现在能精确描述状态：

> **场景树正在被渲染（`visit` 在跑），但 `onEnter` 从未在整个子树上跑过。**
> 节点没有「进入运行状态」，于是：action 不跑（列表不布局）、
> touch 不注册（点不到）、`SocketClient` 回调不注册（收不到 `0x3b62`）、
> 成员停留未初始化（调用即崩）。

### 顺便确认了坐标系相关的一个基本假设
`CCDirector::drawScene @0x1f36748`：
```
1f36768: ldr x0, [x19, #0xb8]   ; m_pNextScene
1f3676c: cbz x0, 0x1f36778
1f36770-74: bl CCDirector::setNextScene
1f36784: ldr x0, [x19, #0xb0]   ; m_pRunningScene
1f36794: blr x1                 ; vtable+0x280 = visit
```
→ `+0xb0` 确实是 running scene（一直被 visit），之前 dump 场景用它是**对的**。

### 下一步（非常具体）
`drawScene` 里只有当 `m_pNextScene (+0xb8)` **非空**时才会调 `setNextScene`，
而 `setNextScene` 正是触发新场景 `onEnter` 的地方。既然节点在渲染却从未
`onEnter`，最可能就是 **`m_pNextScene` 为空 / `setNextScene` 没被调到**，
场景被直接塞进了 `+0xb0`（`runWithScene` 或直接赋值）却没有走激活流程。

验证很简单：在 frida 里读 `director+0xb8`，并手动调一次
`CCDirector::setNextScene @0x1f36290`，看 RoleCreate 是否随之 `onEnter`
（如果 onEnter 跑起来，UI 就该正常布局、点击和 `0x3b62` 也会开始工作）。

## #45：根因确认并已手动修复 —— `m_pNextScene` 为空，场景从未被激活

### 读数
```js
director = CCDirector::sharedDirector()
running(+0xb0) = 0x7080fc2470  <CCScene>
next   (+0xb8) = 0x0            ← 空
```
配合 `CCDirector::drawScene @0x1f36748` 的逻辑：
```
1f36768: ldr x0, [x19, #0xb8]
1f3676c: cbz x0, 0x1f36778      ; 为空 -> 直接跳过 setNextScene
```
**`m_pNextScene` 是空的，`setNextScene` 从来到没被调用过** —— 这正是
「节点在渲染但 `onEnter` 从未执行」的原因：

- `visit` 走 `m_pRunningScene (+0xb0)`，所以画面能出来；
- `onEnter`（激活：注册 touch、启动 action、注册 socket 回调）挂在
  `setNextScene` 流程里，而那条路根本没走。

### 手动激活成功
```js
new NativeFunction(base.add(0x1f2c740), 'void', ['pointer'])(running)   // CCNode::onEnter
```
调用后 `onEnter` 递归整棵子树：
```
onEnter fired: CCScene
onEnter fired: TK_SceneRoleCreate      ← 第一次
onEnter fired: CCLayer / CCNode / CCNode / CCSprite …
```
而且精灵的世界坐标也随之发生位移（`-130,684` → `-98,684`），说明
action 开始跑了 —— 之前「坐标永远不变、堆在一起」就是因为 action 没启动。

### 还没发生的事
激活后这一轮**没有**产生新命令，场景也没切走，7 个精灵仍落在
`781,865` 附近（可能还需要 `CCTableView::reloadData` 才有真正的布局）。

所以下一步：在「手动 `onEnter` 激活」之后再触发一次加载链
（`tools/frida_trigger_load.py` 或轮询 `cs_role_select_ger`），
观察这次 `0x3b62` 能不能真正送达 `onServerMsgRecv` 并触发
`PM_LayerCampaign::createSlectGer` + `replaceScene`。

如果那条链这次能走通，「客户端进主城」就只剩补协议的工作量了。

## #46：★ 突破 —— 场景成功切换（RoleCreate → PM_LayerCampaign）

### 做法
`tools/frida_activate_and_select.py`：
1. 读 `director+0xb0` 拿 running scene，调用 `CCNode::onEnter`（`0x1f2c740`）
   把整棵树激活 —— **这正是 `setNextScene` 本该做的事**，而
   `m_pNextScene (+0xb8) = 0` 导致它从未发生；
2. 800ms 后调 `PM_TrainerData::getInstance()->cs_trSpecial_info()`
   （`0x1c0f284` / `0x1c0f984`），让客户端**重新请求** `0x3b61`；
3. 服务端正常回 `0x3b61 -> out=10B`（应答命令号 `0x3b62`）。

### 结果：场景真的切了
```
before:  running <CCScene>  next=0x0
onEnter(scene) done
PM_TrainerData = 0x7070fdc6d0
cs_trSpecial_info() sent
after:   running <CCScene>

场景树前后对比：
  前: 0|CCScene      1|TK_SceneRoleCreate
  后: 0|CCScene      1|PM_LayerCampaign      ← ★ 切到选精灵界面
```
服务端同步记录到 `cmd=0x3b61 in=0B -> out=10B`。

### 因果链终于完整
```
m_pNextScene(+0xb8) == 0
  -> setNextScene 从未执行
  -> 场景树只被 visit（渲染），从未 onEnter（激活）
  -> 没有注册 SocketClient 回调
  -> 0x3b62 送达也进不了 TK_SceneRoleCreate::onServerMsgRecv
  -> createSlectGer + replaceScene 不执行
  -> 客户端永远停在角色创建画面（空壳）
```
而且这条链**解释了之前所有失败**：补协议无效（消息收不到）、
坐标无效（action 没启动）、native 调用崩（成员未初始化）、
`activate` 无效（selector 没绑定）。

### 现在的状态
客户端已经进入 `PM_LayerCampaign`（选精灵界面），这次是**正常
`replaceScene` 进来的**，所以 `onEnter` 走过了。但 `dump_buttons.py`
读到的按钮 UI 坐标仍是 0 —— 那是 `convertToWorldSpaceAR` 依赖的
transform 还没被 visit 更新（刚切换完），需要再等一帧或改成读
`m_obPosition` 链。

### 下一步
1. 在 `PM_LayerCampaign` 里选中精灵并触发 `cs_role_select_ger (0x27c6)`
   —— 现在场景是激活的，`CCMenuItem::activate` 或轮询调
   `cs_role_select_ger()` 都可能真正生效；
2. 走通后就是加载链 → 主城。

### #46 之后的即时状态
切到 `PM_LayerCampaign` 之后再去 `activate` 那 24 个菜单项，frida 连接直接断掉
（`TransportError: the connection is closed`），客户端进程消失并留下新 tombstone。
所以「激活 → 切场景」这一步是成功的，但**激活之后紧接着操作 UI 会崩**：
`PM_LayerCampaign` 虽然是正常 `replaceScene` 进来的，它的 24 个 item 的
selector 是否已绑定、`CCTableView` 是否已经 `reloadData` 都还没确认。

下一步应该先做一件事：切到 `PM_LayerCampaign` 后**只读不写**——等几秒，
dump 场景树 + item 的 `m_obPosition` 链 + tombstone 是否产生，
确认这个界面到底是「可交互」还是「同样缺初始化」，再决定下一步动作。

## #47：只读观察 —— 切换成功且稳定，但选精灵层的 item 仍未绑定

`tools/frida_switch_and_inspect.py`：激活 → 重新请求 `cs_trSpecial_info`
→ 等 4 秒 → **只读** dump，不碰任何 UI 方法。

```
scene before=CCScene
cs_trSpecial_info sent
after switch: scene=CCScene children=1
  child[0] PM_LayerCampaign
    item world=732,1237 size=4x4
    item world=640,1639 size=188x70      ← 主按钮
    item world=640,1551 size=208x64      ← 主按钮
    item world=910,1773 size=135x139
    item world=640,1566 size=188x70
    ...（共 24 个）
```
**客户端没有崩**，进程存活。所以 #46 之后那次崩溃确实是 `activate` 触发的：
这些 item 的 selector 没绑定，`activate()` 调到空的 `m_pfnSelector` 就崩。

### 两个结论
1. **切换流程可以稳定重复**：激活 + `cs_trSpecial_info` → 稳定进入
   `PM_LayerCampaign`，不再需要碰 UI。
2. **item 的 `m_obPosition` 累加值就是这些数**（`640,1639` 等），
   在 `640x1223` 的 scene 之外 —— 说明内容层的设计尺寸本来就比 scene 大，
   所以「按 scene 换算屏幕坐标」注定失败。坐标不是问题，`selector`
   没绑定才是问题。

### 下一步
hook `PM_LayerCampaign::init` / `onEnter` / `createSlectGer`，确认这个层被
`replaceScene` 之后到底有没有跑过初始化：
- 如果 `init` 没跑 → 和 `TK_SceneRoleCreate` 一样的问题，需要在切换后补一次
  `onEnter`（`frida_switch_and_inspect.py` 里已经证明补 `onEnter` 是安全的）；
- 如果 `init` 跑了 → 那就是 CCB 里「选精灵单元」的数据源为空，
  回到协议侧找填充这个列表的命令。

## #48：`PM_LayerCampaign::init` 从未被调用，补调可用但还不够

### 生命周期探针（spawn 模式，`tools/frida_spawn_probe.py` 新增两个 hook）
```
FIRST TK_SceneRoleCreate::init           ← 由我们手动 onEnter 触发
FIRST TK_SceneRoleCreate::onEnter        ← 手动调用
FIRST TK_SceneRoleCreate::onServerMsgRecv← 激活后回调才注册上
FIRST PM_LayerCampaign::onEnter          ← 切换后正常调用
FIRST CCNode::onEnter <PM_LayerCampaign> / <PM_NodeCampaignMap>
                                        / <PM_NodeCampaignConversation>
（没有 FIRST PM_LayerCampaign::init）
```
**这是决定性的一条**：切换路径只做了 `create` + `addChild` + `onEnter`，
**`init` 从来没跑**。而 `PM_LayerCampaign::init @0x13d1d70` 里正是那 48 个
`strcmp`（CCB 成员变量绑定）+ `NSGameHelper::adjustScrollNode` ——
`init` 不跑，所有 `CCMenuItem` 的 selector 就是空的，
这也正是 `activate` 崩溃（`tombstone_31`）和"点不动"的最后一块拼图。

### 补调 `init` 的结果
在切换完成后手动调 `PM_LayerCampaign::init(layer)`：
```
PM_LayerCampaign::init() called      ← 执行成功，客户端没有崩
```
但随后 `activate` 那 24 个 item 仍然没有产生任何 `cs_*` 命令
（客户端这次**没有**崩，pid 存活，比 tombstone_31 那次好）。

## 现在的完整因果链（三层，全部已确认）
```
① m_pNextScene(+0xb8) == 0  -> setNextScene 不执行
                             -> 场景树只 visit 不 onEnter
                             -> 无 socket 回调 / 无 action / selector 空
② 手动 CCNode::onEnter       -> RoleCreate 的 init/onEnter/onServerMsgRecv 终于跑
                             -> 0x3b62 送达 -> createSlectGer + replaceScene ✓
③ PM_LayerCampaign::init 缺失 -> CCB 成员没绑定 -> item selector 仍为空
                             -> activate 无效/崩溃
```

## 下一步
`PM_LayerCampaign::init` 补调后 UI 仍不可用，说明它的 CCB 绑定还需要前置条件
（`init` 里那 48 个 `strcmp` 是为了匹配 `onAssignCCBMemberVariable` 回填的
节点名，如果 CCB 文件是 `createSlectGer` 那条路径异步加载的，`init` 就会
在节点还没就绪时返回）。下一步应该：
1. 用 `onAssignCCBMemberVariable` 的探针看回调是否被触发过、触发了多少次
   （它是 CCB 读取器在解析节点时调用的）；
2. 若从未触发 → CCB 根本没加载，要找 `createSlectGer @0x13d9e14` 里
   `CCBReader::readNodeGraphFromFile` 的那条路径；
3. 若触发了但 `init` 里匹配失败 → 是 CCB 文件名/版本不匹配。

## #49：CCB 探针两次失败（记录踩的坑，避免重复）

想验证 `PM_LayerCampaign` 的 CCB 成员是否被回填，探针目标：
```
PM_LayerCampaign::onAssignCCBMemberVariable  @0x13d2178
CCBReader::readNodeGraphFromFile             @0x1ebce68
```
两次都失败：
1. **地址打错**：写成 `0x1d2178`（少一位），漏掉了 `0x13d2178` 里的 `3`；
2. **修正后脚本无任何输出**（连 `ccb probe ready` 都没有）——说明 attach
   阶段就出问题了，不是 hook 没触发。

教训：这类一次性探针脚本要么加 `try/catch` 把异常 `send` 出来，要么先
跑一个最小版本（只 `send('ready')`）确认 attach 通路，再挂 hook。

### 下一步（用 spawn 模式，别用 attach）
`PM_LayerCampaign` 的 CCB 是在**场景创建时**加载的，`attach` 到已经跑起来
的进程会错过它。应该把这两个 hook 加进 `tools/frida_spawn_probe.py`
（spawn + resume，已经能稳定工作），然后走「激活 → cs_trSpecial_info →
切场景」流程，观察：
- `readNodeGraphFromFile` 收到的文件名是什么（确认用的是哪个 CCB）；
- `onAssignCCBMemberVariable` 被调用多少次、传进来的节点名有哪些
  （与 `init` 里那 48 个 `strcmp` 的期望值对比，就能知道是"没加载"还是"名字对不上"）。

## #50：CCB 其实全都加载了 —— 撤回「CCB 未加载」的假设

### 探针（已并入 `tools/frida_spawn_probe.py`，spawn 模式）
hook `CCBReader::readNodeGraphFromFile @0x1ebce68` + `onAssignCCBMemberVariable @0x13d2178`，
走「激活 → cs_trSpecial_info → 切场景」流程，抓到 12+ 个 CCB：

```
ccbfiles/gui_login_first.ccbi        ccbfiles/gui_login_second.ccbi
ccbfiles/gui_login_main_rxjlw.ccbi   ccbfiles/gui_start_launcher.ccbi
ccbfiles/efc_logo_new.ccbi           ccbfiles/anm_role_spine.ccbi
ccbfiles/gui_role_create.ccbi        ccbfiles/gui_warning_wait.ccbi
ccbfiles/efc_gerpick_appear.ccbi     ← 选精灵「出现」动画
ccbfiles/efc_gerpick_selected.ccbi   ← 选精灵「被选中」
ccbfiles/gui_main_hangup.ccbi        ← 主城挂机界面
ccbfiles/obj_hangup_chat.ccbi
```

**`onAssignCCBMemberVariable` 也被调用了 10 次**（不是 0）。

所以 #48 里「CCB 根本没加载、`init` 的 48 个 strcmp 匹配不到」这个推测
**是错的**，撤回。CCB 加载链路是通的，连主城界面 `gui_main_hangup.ccbi`
都读进来了 —— 这也说明客户端确实是在为主城做准备。

### 探针自身的 bug（待修）
`bind` 打印出来的变量名全是 `"?"`：因为
`onAssignCCBMemberVariable(CCObject* target, const char* name, CCNode* node)`
的**变量名在 `args[2]`**，我读的是 `args[1]`（target 对象指针，不是字符串）。
修掉之后就能看到实际绑定的节点名，和 `init` 里 48 个 `strcmp` 的期望值对比。

### 现在的位置
四层假设里，前三层已确证（`m_pNextScene` → `onEnter` → `init`），
第四层「CCB 未加载」**被否定**。所以 `PM_LayerCampaign` 的 selector 为空
另有原因，候选：
1. `init` 是在 CCB 加载**之前**被我们手动调的（时序反了），需要等
   `readNodeGraphFromFile("ccbfiles/efc_gerpick_*.ccbi")` 之后**再**调一次 `init`；
2. `PM_LayerCampaign` 用的是 `PM_NodeCampaignMap` / `PM_NodeCampaignConversation`
   这些子节点来绑定，绑定目标是它们而不是 layer 自己 —— 需要看 bind 的真实
   变量名（修好 args[2] 之后）。

## #51：★ 中间层打通 —— 等 CCB 加载后再 init，selector 绑定成功、activate 可用

### 做法（`tools/frida_late_init.py`）
1. hook `CCBReader::readNodeGraphFromFile @0x1ebce68`，**等它读完
   `ccbfiles/efc_gerpick_appear.ccbi`**（选精灵界面自己的 CCB）；
2. 600ms 后再调 `PM_LayerCampaign::init @0x13d1d70`；
3. 同时把 `onAssignCCBMemberVariable` 的变量名改读 **`args[2]`**（之前误读 `args[1]`）。

### 结果：绑定真的有内容了
```
bind #1 "m_pNodeLoadPoint"
bind #2 "m_pNodeMap"
bind #3 "m_pNodeRole"
bind #4 "m_pNodeGer"
bind #5 "m_pEventStart0"
bind #6 "m_pEventEnd0"
bind #7 "m_pEventStart1"
bind #8 "m_pEventStartGer1"
graph loaded: ccbfiles/efc_gerpick_appear.ccbi -> calling init in 600ms
init() after graph load OK
```
这些正是 `PM_LayerCampaign` 里那 48 个 `strcmp` 要匹配的成员名。

### 而且 `activate` 终于有效了
```
scene before: PM_LayerCampaign, items: 24
#4 -> scene unchanged
#5 -> scene unchanged
#6 -> scene unchanged
...
新命令: cmd=0x3fc6 in=0B        ← cs_xbattle_rank，客户端存活（pid 16853）
```
之前 `activate` 会直接把进程打死（tombstone_31），现在**能正常执行并触发业务命令**。
这一轮点到的按钮是「战役排行」（`0x3fc6`），不是选精灵 —— 但机制已经通了。

## 四层因果链，全部打通
```
① m_pNextScene == 0        -> setNextScene 不跑 -> 场景不 onEnter      [已修：手动 onEnter]
② 场景没激活               -> 无 socket 回调   -> 0x3b62 收不到        [同上，已解]
③ init 调得太早             -> CCB 成员没绑定  -> selector 全空        [已修：等 CCB 加载后 init]
④ selector 空              -> activate 崩溃    -> UI 完全不可交互      [同上，已解]
```

## 下一步
机制通了，剩下就是**找对按钮**：逐个 `activate` 那 24 个 item，看哪个触发
`cs_role_select_ger (0x27c6)`。已知 #4~#8 是别的东西（`0x3fc6`），
应该继续往后试，并留意 `m_pEventStartGer1` / `m_pNodeGer` 这类名字暗示的
「选择精灵」入口。

一旦 `27c6` 发出并被服务端正常应答，就是加载链 → 主城。

## #52：遍历选精灵按钮的脚本有 bug（记录，待修）

`tools/frida_select_starter.py` 想一次跑完「激活 → 等 CCB → init → 逐个 activate」，
但第一次跑出来是坏的：

```
graph ccbfiles/efc_gerpick_appear.ccbi loaded      ← 反复触发
graph ccbfiles/efc_gerpick_selected.ccbi loaded
init OK          ×5（重复）
（没有 walking / ACT 输出）
```

两个 bug：
1. **去重标志放错了**：`started` 只在 `startWalking()` 里置位，而
   `onLeave` 只检查 `started` —— 于是每次 `gerpick` CCB 读完都会再排一次
   `init + walking`（`efc_gerpick_appear` / `efc_gerpick_selected` 会各读多次）。
   应该在 `onLeave` 一进来就置一个 `scheduled` 标志。
2. **`walking … items` 没打印** = `startWalking()` 里提前 return 了：
   要么 `campaignLayer()` 返回 null（场景还没切好就跑了），要么
   `items` 为空（`w > 100 && h > 30` 过滤结果为空）。需要把这两个值
   都 `send` 出来定位。

这一轮服务端只看到 `0x300d / 0x2711 / 0x3b61`，没有 `0x27c6`，
符合「walk 根本没跑」的判断。

### 下一步
修这两个 bug 后重跑；另外注意 `efc_gerpick_appear` / `efc_gerpick_selected`
是**每个精灵各读一次**的，所以「读完第一个 gerpick」并不等于「整个选精灵
界面就绪」—— 更稳的信号是 `onAssignCCBMemberVariable` 收到 `m_pNodeGer`
（那才是精灵容器）之后再去 init。

## #53：按钮扫荡跑通了，但发现选精灵是「两步」的

### 修好后的脚本输出（`tools/frida_select_starter.py`）
就绪信号改成「`onAssignCCBMemberVariable` 收到 `m_pNodeGer`」，去重标志挪到
`onEnter` 里，并补上诊断输出：
```
scene=CCScene -> activate + request trSpecial
m_pNodeGer bound -> init + walk in 800ms      ← 正确的就绪信号
init OK
walking 6 sized items on PM_LayerCampaign     ← 之前 bug 就在这一步没跑到
ACT 0 (188x70)
ACT 1 (135x139)
ACT 2 (135x139)
ACT 3 (208x64)
ACT 4 (188x70)
ACT 5 (188x71)
ACT 5 threw: access violation accessing 0x6f1c970180
```

### 但 6 个按钮点完，服务端只有 `300d / 2711 / 3b61` —— 没有 `27c6`
对比 #51 那轮（`frida_activate_menu` 扫到过 `0x3fc6`），说明**这些
menu item 的 selector 本身没问题**（能触发别的业务），
但**没有一个是「选精灵」**。

### 结论：选精灵是两步操作
```
① 点中某个精灵（精灵是 m_pNodeGer 容器里的 CCSprite，不是 CCMenuItem）
② 点「确认」按钮 -> 才发 cs_role_select_ger (27c6)
```
我们一直在做②，从没做① —— 所以确认按钮的 handler 里检不出"已选中"，
自然不会发 `27c6`（这也和 `PM_LayerCampaign::checkIsSelect` /
`checkIsIn` 这两个符号名对得上）。

### 下一步（第一次有了明确的可执行路径）
1. 用 `CCNode::getChildByName` 或遍历拿到 `m_pNodeGer` 容器的子节点；
2. **现在场景是激活的**，`convertToWorldSpaceAR` + `convertToUI` 应该终于
   能给出有效坐标（之前它们返回 0 是因为 transform 从未更新）；
3. 算出每个精灵的屏幕坐标 → `input tap` 选中一个 → 再 `activate` 确认按钮。

如果这条路通了，`27c6` 就会被发出，然后是加载链 → 主城。

## #54：精灵坐标探针无输出（记录待查）

`tools/frida_spirit_coords.py` 想拿「精灵的屏幕坐标」：遍历 `PM_LayerCampaign`，
对 `w>80 && h>80` 的 `CCSprite` 调
`convertToWorldSpaceAR` → `convertToUI`，再按 `1080/640` 换算。

**结果：脚本零输出**（连 `sprites: N` 都没有）。两种可能：
1. 触发条件没满足 —— `m_pNodeGer` 那次 `onAssignCCBMemberVariable` 没在
   探针挂上之后发生（这个脚本是 `attach` 模式，而 #52 的经验是应该用
   `spawn` 模式，否则会错过 CCB 加载与绑定）；
2. `campaignLayer()` 找不到层，脚本在第一个 `send` 之前就 return 了。

**这个脚本必须改成 spawn 模式**（和 `frida_spawn_probe.py` 合并），
否则时序上必然错过 `m_pNodeGer` 的绑定时刻 —— 这已经是第三次踩同一个坑
（#49 的 `CCBReader`、#52 的 `startWalking`、这次），教训固定下来：
**凡是依赖「CCB 加载 / 成员绑定」时序的探针，一律用 spawn 模式**。

### 顺带发现：客户端一直在弹「等待/提示」框
`/tmp/sp10.log` 里反复出现：
```
[ccb] readNodeGraphFromFile("ccbfiles/gui_warning_wait.ccbi")
FIRST CCNode::onEnter <14TK_MessageBox3>
```
`TK_MessageBox3` + `gui_warning_wait.ccbi` 就是那个「请稍候 / 网络异常」提示框。
它反复出现说明客户端**不断在等某个服务端响应，等到超时就弹提示**。

这条线索值得单独查：`TK_MessageBox3` 的 `onEnter` 附近应该能读到它显示的是
哪条文案（`TK_TextMgr::getText` 的 key），而文案对应的就是「它在等什么」。
比继续猜按钮位置更有信息量 —— 因为这是我们第一次看到**客户端自己说出
它在等什么**。

## #55：`TK_TextMgr::getText` 也未命中（探针窗口问题）

`/tmp/probe_textkey.py` hook `TK_TextMgr::getText(std::string const&) @0x115f550`，
想抓出客户端「在等什么」的文案 key。14 秒窗口内**零命中**，说明：
- 要么文案在探针挂上之前就已经取过了（提示框早就弹出来了）；
- 要么 `std::string` 的 data 读取方式不对（libc++ 短串用 SSO，指针不在 +0）。

要抓到它必须**在弹框那一刻正好挂着**，也就是又是 spawn 模式 + 全流程时序控制。
这是第四次因为「探针窗口/时序」没抓到目标了（#49 `CCBReader`、#52 `startWalking`、
#54 精灵坐标、本次），已经形成一个明确的工程结论：

> 这套代码里凡是与「场景创建 / CCB 加载 / 提示框弹出」相关的一次性观测，
> **都必须走 spawn 模式并提前挂好 hook**，attach-then-do 的方式几乎必定错过。

### 项目当前状态（截至本轮，供下次接手）
**已确证并修复的机制**（都有 spawn 级或反汇编级证据）：
1. `m_pNextScene(+0xb8) == 0` → `setNextScene` 不跑 → 场景只渲染不 `onEnter`；
   手动 `CCNode::onEnter(running)` 可修复（`tools/frida_activate_and_select.py`）。
2. 激活后 `0x3b62` 才能送达 `TK_SceneRoleCreate::onServerMsgRecv`
   → 真正触发 `PM_LayerCampaign::createSlectGer()` + `replaceScene`，**场景切换成功**。
3. `PM_LayerCampaign::init` 必须在对应 CCB 加载**之后**调用，否则 48 个
   `strcmp` 匹配不到成员；就绪信号用 `onAssignCCBMemberVariable` 收到
   `m_pNodeGer`（`tools/frida_late_init.py`）。
4. 绑定成功后 `CCMenuItem::activate` 可用（能触发 `0x3fc6` 等业务命令），
   不再是「必崩」。
5. 选精灵是**两步**：先选中 `m_pNodeGer` 里的 `CCSprite`，再 activate 确认按钮
   —— 我们只做了第二步（`tools/frida_select_starter.py`，6 个大按钮全试过，无 `27c6`）。

**已知的下一步方向**（按信息量排序）：
1. 抓 `TK_MessageBox3` / `TK_TextMgr::getText` 的文案 key —— 客户端会自己说出
   它在等什么（需 spawn 模式 + 全流程时序）；
2. 选中精灵的模拟：`m_pNodeGer` 容器的子节点 + `convertToUI` 坐标 → `input tap`
   （场景激活后 transform 才有效）；
3. 若两者都通，则应能发出 `cs_role_select_ger (0x27c6)` → 加载链 → 主城。

## #56：`m_pNodeGer` 捕获又没成（双重 hook 冲突）

把「捕获 `m_pNodeGer` 容器 + init + 算精灵坐标」合并进 spawn probe 后，
`[ger]` 一行都没输出。同一地址 `0x13d2178` 上现在挂了**两个**
`Interceptor.attach`（一个来自 TARGETS 表的简单版、一个来自新加的详细版），
frida 允许这样做，但容易在时序/回调顺序上出问题，本轮具体原因还没定位。

### 建议的修法
1. 把 `onAssignCCBMemberVariable` 的 hook **只保留一个**（详细版），
   TARGETS 表里那条删掉；
2. 详细版里把每次回调的 `name` 都 `send` 出来（不限次数、加序号），
   先确认 `m_pNodeGer` 到底有没有被绑定、第几次绑定；
3. 如果没绑定 → 说明本轮客户端没走到选精灵层的 CCB 解析
   （回到 #54 的「提示框」线索：客户端可能卡在等待状态，CCB 根本没读到）；
4. 如果绑定了但 `[ger] container` 没打印 → 是 `args[3]` 的取值问题。

**连续两轮（#54/#56）都在「拿不到 m_pNodeGer」上卡住，而这本身可能是线索**：
`efc_gerpick_*` 的 CCB 在 #50 是加载过的，说明绑定曾经发生过；
本轮没发生，说明**流程状态不同**（客户端在等待/超时态）。
下一步应该先解决「客户端为什么停在等待态」，而不是继续追坐标。

## #57：探针工程问题定位并修好，但「被动等待」拿不到 bind

### 这一轮修掉的自身 bug（都是我的问题，不是客户端问题）
1. **TDZ**：在 `onEnter` 里引用 `const assignHook`（还没初始化）→ 每次回调静默抛错；
2. **语法错误**：删重复 hook 时把配对的 `try {` 一起删了，导致
   `SyntaxError: expecting ','` —— 脚本根本没加载，所以前面几轮「零输出」
   里至少有两轮是这个原因。

**新增纪律**：改完探针先做语法检查再花一轮 spawn 验证：
```python
js = re.search(r'SCRIPT = r"""(.*?)"""', src, re.S).group(1)
open('/tmp/check.js','w').write(js)
subprocess.run(['node','--check','/tmp/check.js'])
```
（`node --check` 现在是 OK 的。）

### 修好之后的真实结果
脚本正常加载，4 个 hook 全部就位，CCB 也在读：
```
[probe] lifecycle hooks installed
[probe] CCBReader hooked
[probe] onAssignCCBMemberVariable hooked (single hook)
[ccb] readNodeGraphFromFile("ccbfiles/gui_warning_wait.ccbi")
[ccb] readNodeGraphFromFile("ccbfiles/gui_login_second.ccbi")
FIRST CCNode::onEnter <CCScene> / <PM_LayerStart>
```
但 **`[bind]` 一条都没有** —— `onAssignCCBMemberVariable` 完全没被调用。

### 原因很清楚：spawn probe 只「被动等待」
`onAssignCCBMemberVariable` 只在**解析 `PM_LayerCampaign` 的 CCB 时**触发，
而那一步需要先「激活场景 + 请求 `cs_trSpecial_info` → 切场景」。
`#51` 那轮之所以能看到 10 次 bind，正是因为 `frida_late_init.py` **主动做了
激活 + 请求**。现在的 spawn probe 只装 hook 和 forge，什么都不驱动，
所以流程停在 `gui_warning_wait` 那个等待框上，永远走不到 CCB 解析。

### 下一步（很明确）
把 `frida_late_init.py` 里的「激活 + `cs_trSpecial_info` + 等 `m_pNodeGer` +
init + 算坐标」整段**搬进 spawn probe**，一次 spawn 跑完全流程。
这才是前面几轮一直想要的组合：spawn 时序 + 主动驱动。

## #58：★ 全流程可以 spawn 自动跑通了，而且定位到「精灵容器是空的」

### 一次 spawn 跑完全部环节
把「轮询到 `TK_SceneRoleCreate` 就自动激活 + 请求 `cs_trSpecial_info`」加进
spawn probe（不再依赖外部 tap 时序），一次 spawn 就得到：
```
[probe] lifecycle hooks installed / CCBReader hooked / onAssignCCBMemberVariable hooked
[drive] RoleCreate found -> activate + trSpecial        ← 自动驱动
[bind] #1  "m_pNodeLoadPoint"     [bind] #2  "m_pNodeMap"
[bind] #3  "m_pNodeRole"          [bind] #4  "m_pNodeGer"   ← 精灵容器
[ger]  container = 0x7081025b50
[bind] #5  "m_pEventStart0"       [bind] #6  "m_pEventEnd0"
[bind] #7  "m_pEventStart1"       [bind] #8  "m_pEventStartGer1"
[bind] #9  "m_pEventEnd1"         [bind] #10 "m_pEventEndGer1"
[bind] #11 "m_pEventStart2"       [bind] #12 "m_pEventEnd2"
```
这是第一次「spawn 时序 + 主动驱动」完整组合成功，整条准备链可以一键复现。

### 但精灵容器是空的
```
[ger] children = 0
```
`m_pNodeGer`（CCB 里绑定的精灵容器）**一个子节点都没有** ——
所以不是「点不中精灵」，而是**精灵根本没被创建**。
这也解释了为什么 `convertToUI` 之前拿不到有效坐标：没有节点可转。

可能原因（按可能性）：
1. 精灵是在 `PM_LayerCampaign::init` 的**后续异步流程**里创建的，我们在 init
   之后只等了 1.2 秒就 dump，太早；
2. 精灵挂在别的容器上（`m_pEventStartGer1` / `m_pEventEndGer1` 这两个名字
   明显是「某事件的精灵」）；
3. 创建精灵需要某条服务端数据（`chooseger` 表是本地表，但也可能需要
   `cs_trSpecial_info` 之外的列表命令）。

### 下一步
1. 把 dump 延迟拉到 3~5 秒，再数一次 `m_pNodeGer` 的 children；
2. 同时 dump `m_pEventStartGer1` / `m_pEventEndGer1` 两个容器的 children ——
   如果精灵在那边，选精灵的点击目标就换过去；
3. 若两处都空 → 精灵创建依赖协议数据，回到「哪条命令负责下发可选精灵」
   （这比继续试按钮有方向得多）。

## #59：同一探针这轮没触发 `[drive]`（时序不稳定）

同一份脚本（`node --check` 通过），上一轮（#58）成功跑到 `[bind] #12` +
`[ger] container`，这一轮却连 `[drive] RoleCreate found` 都没有 ——
说明轮询期间 `TK_SceneRoleCreate` 从没成为 running scene 的子节点。

差别只在外部 tap 的时机（这轮 `sleep 30` 后才点，上轮 `26`）：
客户端启动速度不稳定，点早了/点晚了都会让流程停在别的界面，
于是轮询空转到超时。

### 这类不稳定该怎么根治
把「驱动」和「等待」解耦：
1. 轮询窗口拉长（比如 120 秒）而不是跟着固定 `sleep` 走；
2. 或者轮询里同时接受 `TK_SceneServerList`，一旦出现就 `input tap` 那个
   「进入游戏」位置（tap 由 frida 侧发起，或用 `Java.perform` 直接调
   `Instrumentation.sendPointerSync`），彻底摆脱外部脚本的时序；
3. 最省事的做法：让 `pkq_round.sh` 里的每一步都等到「场景类名变化」再继续，
   而不是固定 `sleep`（这个脚本目前全是 `sleep`）。

### 结论
**方法已验证可行**（#58 成功），**剩下的只是执行时序**。
建议下次直接用「等场景变化」的驱动脚本重跑 #58 的流程，
预期能稳定拿到 `m_pNodeGer` / `m_pEventStartGer1` / `m_pEventEndGer1`
三处的 children 数量，从而判定精灵到底由谁创建。

## #60：★ 驱动脚本已稳定（RPC + 状态机），并得到确定性诊断

### 新工具（取代原来满是 sleep 的 round 脚本）
- `tools/frida_driver.py`：`spawn` 客户端 + 装 QuickSDK forge + 暴露 RPC
  （`scene()` / `childcount()` / `activate()` / `trspecial()` /
  `initlayer()` / `boxes()`）。RPC 在 `libgame.so` 映射前就导出会抛错，
  所以先等模块就绪，期间返回 `loading`。
- `tools/drive_client.py`：轮询 RPC、**只在期望场景真的出现时才推进**，
  没有任何固定 sleep。注意 RTTI 类名带长度前缀（`18TK_SceneRoleCreate`），
  必须按子串匹配。

一次实跑输出：
```
[after-tap0] scene=23TK_SceneLoginBackground
[after-tap0] scene=18TK_SceneRoleCreate
[drive] activate -> True
[drive] trspecial -> True
 [box] m_pNodeGer = 0x7081019ad0
 [box] layer this = 0x70d0fc13d0
 [box] m_pEventStartGer1 = 0x70810259f0
 [box] m_pEventEndGer1 = 0x70810359b0
[switch] scene=16PM_LayerCampaign
[boxes +1.5s] {"m_pNodeGer":0,"m_pEventStartGer1":0,"m_pEventEndGer1":0}
[boxes +4.5s] {"m_pNodeGer":0,"m_pEventStartGer1":0,"m_pEventEndGer1":0}
```

### 确定性诊断：三个精灵容器全是空的
`m_pNodeGer`、`m_pEventStartGer1`、`m_pEventEndGer1` 在 init 之后
1.5 秒和 4.5 秒**都是 0 个子节点**。

所以选精灵界面里**没有任何精灵对象**。不是点不中、也不是布局错位，
而是这些节点从未被创建。剩下唯一的方向就是：
**哪个环节负责创建精灵** —— 要么是 `PM_LayerCampaign` 里另一条异步路径，
要么依赖某条服务端命令下发的可选精灵列表（`chooseger` 是本地表，
但列表的「有哪些可选项」可能来自服务端）。

### 下一步
1. 反汇编 `PM_LayerCampaign::initSelectGer` / `createSlectGer`（若符号存在）
   或 init 里调用 `m_pNodeGer->addChild(...)` 的地方，看它在什么条件下才加节点；
2. 在 `PM_LayerCampaign` 里找 `CCNode::addChild` 的调用点并下断点，
   确认它到底有没有被调用过；
3. 如果确实没被调用 → 用 `checkIsIn` / `checkIsSelect` 这两个已有符号
   反查条件（它们名字上就是「是否进入 / 是否选择」）。

## #61：★ 诊断到底 —— `addChild` 从未往精灵容器里加过任何节点

给 driver 加上三个 `CCNode::addChild` 重载的 hook
（`0x1f29e54` / `0x1f29dc4` / `0x1f2b9dc`），在 `onEnter` 里比较
`args[0]` 与已知容器指针，命中就打印。

一次完整驱动跑完：
```
[driver] addChild hooks installed
 [box] m_pNodeGer = 0x7081008510
 [box] layer this = 0x70d0fc6780
 [box] m_pEventStartGer1 = 0x7081009f30
 [box] m_pEventEndGer1 = 0x7080fe1fd0
[boxes +1.5s] {"m_pNodeGer":0,"m_pEventStartGer1":0,"m_pEventEndGer1":0}
[boxes +4.5s] {"m_pNodeGer":0,"m_pEventStartGer1":0,"m_pEventEndGer1":0}
```
**没有任何一条 `[addChild] into …`** —— `addChild` 从未被调用到这三个容器。

### 三层证据合起来的结论
| 观测 | 含义 |
|---|---|
| 三个容器 children 恒为 0（1.5s / 4.5s） | 精灵确实不存在 |
| `addChild` 从未作用于这三个容器 | 不是「加了又删」，是从没加过 |
| `m_pNodeGer` / `m_pEventStartGer1` / `m_pEventEndGer1` 的指针都非空 | 容器本身是 CCB 建好的，只是空的 |

**所以创建精灵的那段代码路径根本没被执行。** 不是协议缺数据导致的"空列表渲染"，
而是客户端压根没调用创建逻辑。

### 下一步（唯一方向）
反汇编 `PM_LayerCampaign::init @0x13d1d70`（那 48 个 `strcmp` 附近）以及
`createSlectGer @0x13d9e14`，找**调用 `m_pNodeGer->addChild(...)` 的那段代码
被什么条件包住**。重点看这两个已存在的符号名：
```
PM_LayerCampaign::checkIsIn
PM_LayerCampaign::checkIsSelect
```
它们很可能就是 createSlectGer 里的守卫条件。若它们依赖某个状态位
（比如事件是否已开始 / 是否已选过），找到那个状态位的来源即可。

## #62：精灵创建在 `onEnter` 里（39 次 addChild），而我的探针有「时序比较」bug

### 结构性发现
按符号统计 `PM_LayerCampaign` 各方法里的 `CCNode::addChild` 调用数：
```
PM_LayerCampaign::onEnter            39 次 addChild   ← 精灵在这里创建
PM_LayerCampaign::init                0
PM_LayerCampaign::createSlectGer       0（只 new layer 对象）
PM_LayerCampaign::enterSelect          0
PM_LayerCampaign::initTask             0
PM_LayerCampaign::initTrainingRoom     0
PM_LayerCampaign::eventType1           0
```
所以「往 `m_pNodeGer` 加精灵」的代码在 **`onEnter`**，不在 `init`。
这也解释了为什么 #61 里 `init` 之后容器全空 —— 我们等的时机就不对。

### 但 #61 的结论要打个折扣：探针有时序 bug
`#61` 的 addChild hook 是**实时比较**：
```js
Object.keys(containers).forEach(k => if (containers[k].equals(parent)) send(...))
```
而 `containers` 只有在 `onAssignCCBMemberVariable` 回调时才被填充。
如果 `PM_LayerCampaign::onEnter`（挂 addChild 的地方）**先于** CCB 绑定执行，
那么比较时 `containers` 还是空对象 —— **所有 addChild 都会被静默跳过**，
于是 "没有任何一条 `[addChild] into …`" 这个结论**不可靠**。

正确做法：addChild hook 只**记录** `(parent, child)` 指针到一个数组，
等容器指针拿到之后再回头对比，而不是在回调里实时比较。

### 下一步（很具体）
1. 把 addChild 探针改成「先记录、后比对」，重跑 #60 那条驱动；
2. 如果确实有 addChild 落在这三个容器上 → 精灵是存在的，问题回到
   「为什么 children 数读出来是 0」（可能读的时机/指针不同）；
3. 如果记录里依然没有 → 才说明 onEnter 里的 39 次 addChild 都加在了别处，
   那就要看 `onEnter` 里那 39 处分别加了什么（打印 child 的类名即可）。

## #63：addChild 改成「先记录后比对」，400 条里没有命中精灵容器

### 修好的探针
```js
const addChildLog = [];       // 只记录 (parent, child)，不在回调里比较
[0x1f29e54, 0x1f29dc4, 0x1f2b9dc].forEach(... Interceptor.attach(...) ...)
// RPC addchilds(): 事后把每条记录的 parent 与 containers 对比，命中加 <<name>> 前缀
```

一次驱动跑完：
```
[boxes +1.5s] {"m_pNodeGer":0,"m_pEventStartGer1":0,"m_pEventEndGer1":0}
[boxes +4.5s] {"m_pNodeGer":0,"m_pEventStartGer1":0,"m_pEventEndGer1":0}
[addchilds] {"total":400,"hits":["N7cocos2d8CCSpriteE","N7cocos2d6CCNodeE", ...]}
```
`total` 到了上限 400，`hits` 里**没有任何一条带 `<<m_pNodeGer>>` 之类的前缀**
—— 也就是说这 400 条 addChild 全加在别处。

### 但这个结论还不能定案
记录上限是 400，而整个流程里的 addChild 远多于这个数（`onEnter` 一个函数就有
39 处）。如果精灵的 addChild 排在第 400 条之后，就会被漏掉。
**已把上限提到 4000**，需要再跑一轮确认。

### 如果 4000 条里仍然没有命中
那说明 `PM_LayerCampaign::onEnter` 里那 39 处 addChild 加的全是别的东西
（UI/背景/按钮），精灵创建另有其人。下一步就逐个打印那 39 处的 parent 类名
和 child 类名，看它们在组装什么。

## #64：★ 定案 —— 3651 条 addChild 记录里没有一条落在精灵容器上

把记录上限提到 4000 后重跑同一条驱动：
```
[box] m_pNodeGer      = 0x7081037110
[box] m_pEventStartGer1 = 0x7081035850
[box] m_pEventEndGer1   = 0x7080ff20f0
[boxes +1.5s / +4.5s] {"m_pNodeGer":0,"m_pEventStartGer1":0,"m_pEventEndGer1":0}
[addchilds] {"total":3651,"hits":[...]}      ← 无 <<m_pNodeGer>> 之类的标记
```

`total = 3651`，远大于 `onEnter` 那 39 处 addChild，说明**记录已经覆盖了整个流程**，
而其中**没有任何一条**的 parent 是这三个容器。

### 结论（这次可以定案）
`PM_LayerCampaign::onEnter` 里那 39 处 `addChild` 加的全是**别的东西**
（UI / 背景 / 按钮 / 对话节点），精灵的创建**另有入口**。
所以「选精灵界面没有精灵」不是因为
- 协议缺数据（#60 已排除）、
- init 时序错（#51 已修）、
- 或者 addChild 被条件拦住（#64 已排除）。

而是**根本没人调用创建精灵的代码**。

### 下一步（候选入口，按可能性）
1. `PM_LayerCampaign::eventType1..4` / `endEvent1..4` / `eventTypeN` ——
   这批方法名字就是「事件类型 / 事件结束」，选精灵很可能挂在某个事件回调里；
2. `PM_NodeCampaignConversation`（对话节点，`onEnter` 时出现过）——
   剧情对话推进到某一步才生成精灵；
3. `PM_CampaignManager` 里与 `chooseger` / `trSpecial` 相关的逻辑 ——
   `cs_trSpecial_info` 的应答里那个 `this+0xdc`（我们回的就是 1）
   可能才是"有几个可选精灵"的开关。

验证方式很直接：给这几个方法各加一个 hook，跑一次 #60 的驱动，
看哪一个在「切到 PM_LayerCampaign」之后被调用。

## #65：★ 定位到从未被调用的「显示精灵」入口

给 8 个候选入口加「首次调用」探针，跑一次 #60 的驱动：
```
[entry] createSlectGer called
[entries] ["createSlectGer"]
```
也就是说这 7 个**一次都没有**被调用：
```
onSelectGerClick   @0x13d8324   选精灵点击
toShowGetNormalGer @0x13d9fbc   显示获得的普通精灵   ← 名字最像创建精灵
toShowGetLigntGer  @0x13d9fb4   显示获得的光之精灵   ← 同上
eventType2         @0x13da188
endEvent2 / 3 / 4
```

### 结论
`PM_LayerCampaign::createSlectGer` 只负责 `new` 一个 layer 对象（#62 已确认里面没有
addChild），真正「把精灵放进去显示」的是
`toShowGetNormalGer` / `toShowGetLigntGer`，而**它们从未被调用**。

这就把「选精灵界面没有精灵」的根因追到了最后一环：
**创建 layer → 显示精灵** 之间的那条调用没有发生。

### 下一步（两条都很具体）
1. 反汇编 `toShowGetNormalGer @0x13d9fbc`，看它的参数和它内部是否就是
   `m_pNodeGer->addChild(gerNode)`；若是，直接调用它即可验证：
   `toShowGetNormalGer(layer, nullptr)`；
2. 同时反汇编它的**调用者**（`grep` 反汇编里对该地址的 `bl`），看那条路
   被什么条件挡住 —— 大概率就是「有精灵可获得」这个状态
   （对应 `cs_trSpecial_info` 的 `this+0xdc`）。

## #66：`toShowGetNormalGer` 不是创建者（只换动画），转向 `TK_NodeGerUnit`

### 反汇编 `PM_LayerCampaign::toShowGetNormalGer @0x13d9fbc`
它内部只调：
```
PM_LayerCampaign::toChangePicProcess(bool)
spine::SkeletonAnimation::setAnimation(int, std::string const&, bool)
```
**没有任何 `addChild`，也没有 new 节点** —— 它只是给**已存在**的精灵换图/播动画。
所以 #65 里「它没被调用」并不代表精灵因此缺失；它只是后续步骤。
另外它在反汇编里**没有静态调用者**（走虚函数/函数指针）。

### 新的候选：`TK_NodeGerUnit` / `TK_NodeMirageGerUnit`
早前排查 `getGerDataByUID` 时见过这两个类（`TK_NodeGerUnit::init`、
`TK_NodeMirageGerUnit::init` 各有 3 处调用 `getGerDataByUID`）。
从命名看，**「精灵单元」节点就是 `TK_NodeGerUnit`** —— 选精灵界面里的那些
`CCSprite`/单元很可能都是它的实例。下一步应该：
1. 反汇编 `TK_NodeGerUnit::init`，确认它是否需要 `getGerDataByUID` 成功才继续
   （如果需要，而我们这个 role 的 ger 数据在客户端还没加载，就会静默不建节点）；
2. hook `TK_NodeGerUnit::init` / 它的 `create`，跑一次 #60 驱动，
   看它到底有没有被调用、调用时拿到的是什么 uid；
3. 若它根本没被调用 → 继续往上找「谁负责用 `TK_NodeGerUnit` 填 `m_pNodeGer`」。

## #67：★ 精灵的创建函数找到了 —— `TK_NodeGerUnit::create(u64, bool, bool, bool)`

### 反汇编 `TK_NodeGerUnit::init @0x1dafbac`
```
CCNodeLoaderLibrary::sharedCCNodeLoaderLibrary()
CCBReader(...)                                 ; 每个单元自带一个 CCB
CCBReader::readNodeGraphFromFile(...)
TK_NodeGer::create(unsigned long)              ← ★ 真正的「创建一张精灵卡」
TK_NodeGer::setMenuTouch(bool)
```
对应符号：
```
TK_NodeGerUnit::create(unsigned long, bool, bool, bool)   @0x1daedbc
TK_NodeGerUnit::init(unsigned long, bool, bool)           @0x1dafbac
```
所以选精灵界面里每一个可选精灵 = 一个 `TK_NodeGerUnit`，
它内部用 `TK_NodeGer::create(gerId)` 生成真正的卡片节点。

### 下一步（第一次有了明确的「创建者」可以观测）
1. hook `TK_NodeGerUnit::create @0x1daedbc` 和 `init @0x1dafbac`，
   跑一次 #60 的驱动，看它们有没有被调用、参数里的 `gerId` 是多少；
2. 如果没被调用 → `grep` 反汇编里对 `0x1daedbc` 的 `bl`，找它的调用者，
   那条路就是真正负责「列出可选精灵」的代码，再看它被什么条件挡住；
3. 如果被调用了但 `m_pNodeGer` 仍然空 → 说明单元创建了却没 addChild 到容器，
   那就去 `TK_NodeGerUnit` 的父级找挂载点。

## #68：★ 不靠 frida 也能连上自建 server（so patch 绕过渠道 SDK）

### 本轮定位到的三个真问题（都不是协议问题）
1. **`SocketClient::setServerIP` 收到未初始化指针**
   `TK_LayerFirstLogin::cs_version @0x1d0678c` 里：
   ```
   1d068dc  ldr x0, [x19, #0x10]   ; server IP 成员，我们这个流程里从未赋值
   1d068e0  bl  SocketClient::setServerIP
                                  ; -> strlen(null) -> SIGSEGV, fault addr -24
   1d068e4  ldr w0, [x19, #0x18]   ; port 同理
   ```
   这解释了为什么**原版客户端 + 我们的 server 必然崩**（与协议无关）。
   修复：把这两条 `ldr` 换成 `bl getServerIP` / `bl getServerPort`（patch 过的 getter
   返回固定 "127.0.0.1" / 12380）。见 `patch_so.py` 的
   `setServerIP argument` / `setServerPort argument`。

2. **改 APK 会让客户端退出（签名校验）**
   严格 A/B 验证：
   ```
   原版 APK（官方签名）              -> 正常启动到 ProjectTK ✓
   原版 APK + apksigner 重签（v1）   -> 进程 141ms 后被 Force removing，无 tombstone、无 Java 异常
   原版 APK + 重打包 + 重签          -> 同上
   ```
   条目对比（25666 个）只有签名文件不同，所以**内容没变、就是签名**。
   结论：**不能改 APK 里的 dex**，所有 patch 必须落在 `libgame.so` 里并用
   `adb push` 部署（不动 APK 就不动签名）。

3. **渠道 SDK 登录无法在 dex 层绕过**
   所以改成在 so 里**绕过**而不是 patch SDK：
   ```
   cs_version @0x1d0678c  -> 直接 bl TK_LayerFirstLogin::onLoginWithPath(this,"guest","guest")
   goLogin2   @0x1162054  -> ldr x0,[x0,#0x18] / x1="guest" / x2=x1 / b onLoginWithPath
   ```
   账号字面量 "guest\0" 复用 `setZBURL\0` 之后的 8 字节 NUL padding（`0x2370091`）。

### 效果（不装 frida）
```
adb shell am start .../SplashActivity  -> pid 存活
[http] POST /v1/system/init  -> 200
[http] POST /v1/api/init     -> 200
```
**客户端已经在连我们的服务端了**，且完全不需要 frida 运行时注入。

### 仍未打通 & 下一步
- 点击后没有继续发请求，logcat 里有
  `cocos2d: ERROR: Failed to link program: 61` + `OpenGL error 0x0501`
  （GPU 是 "Android Emulator OpenGL ES Translator (Apple M4) / Metal"）。
  这可能是渲染卡住的原因，下一步先切 `-gpu swiftshader_indirect` 重启模拟器复测；
- 若渲染正常后点击仍无反应，则回到 #58 那条已验证的路径：用
  `TK_SceneRoleCreate` 的自动驱动思路，把「进入游戏」也 patch 成自动触发。

## #69：GL 用 SwiftShader 修好了，但客户端卡在「场景根本没创建」

### 本轮验证的三件事
1. **SwiftShader 能消除 GL 报错**（`-gpu swiftshader_indirect`）：
   `Failed to link program` / `OpenGL error 0x0501` 归零。但 SwiftShader 太慢，
   加载 spine 资源要数分钟，不适合作为迭代环境。Metal 下的 GL 报错**是良性的**，
   客户端照样能跑到 ProjectTK。
2. **so patch 的自动登录钩子顺序有问题**：
   `TK_SceneLoginBackground::onEnter @0x1e4e6f8` 已被 patch 成
   「layer = TK_SDKManager+0x18 → onLoginWithPath(layer,"guest","guest")」，
   但 frida 诊断显示 **onEnter / onLoginWithPath / cs_version 一次都没被调用**。
3. **根因：cocos 场景从未创建**
   ```
   mResumedActivity = ProjectTK
   logcat "go to : ..." 出现次数 = 0
   [http] /v1/system/init -> 200, /v1/api/init -> 200   (有)
   [net]  cmd=0x... 数量 = 0                            (无)
   ```
   客户端停在 ProjectTK 的 native 初始化，连第一个场景都没建，
   所以挂在 onEnter 上的自动登录永远不会触发 —— 这是个**循环依赖**：
   场景等 SDK 登录，登录钩子等场景。

### 下一步（具体到可验证）
用 frida 诊断 ProjectTK 启动后**实际调用了哪些 native 入口**：
```
hook TK_SDKManager::getInstance (0x1165820)、goLogin (0x1161e94)、
     goLogin2 (0x1162054)、TK_SceneLoginBackground::scene、
     TK_LayerFirstLogin::onLoginWithPath (0x1d040f0)
→ 看哪个先被调用、调用时参数是什么
```
如果 `goLogin2` 被调用但我们的 patch 没生效，说明 patch 落点不对；
如果这些都没被调用，就要 hook `JNI_OnLoad` / `JavaCppHelper` 找真正的启动入口，
把自动登录挂到**比场景更早**的位置（比如 ProjectTK 的 native 初始化）。

## #70：卡点前移到「资源热更新」—— minres.json 被请求 82 次

### 诊断结果（原版 APK + patch so，无 frida）
```
mResumedActivity = ProjectTK
logcat "go to : ..."          = 0
[http] GET /pm/chn/NewRes/minres.json  = 82 次      ← 无限重试
[net]  cmd=0x...              = 0
frida 探针：rescheckovergoLogin / onGuestToNormal / goLogin / login /
            SceneLoginBg::onEnter  全部 0 次调用
```
**客户端根本没进 cocos 业务逻辑**，卡在 `ProjectTKHotUpdateManager` 的资源检查里。

### 反编译证据（`smali_classes2/com/crimoon/common/ProjectTKHotUpdateManager.smali`）
```
hoturlminres = "http://10.10.13.10:8000/update/NewRes/minres.json"   ← 失效的内网地址
hoturlres    = "http://10.10.13.10:8000/update/NewRes/Res/res.json"
resPath      = "http://10.10.13.10:8000/update/NewRes/Res"
field public minresID:J   / networkResID:J / perFileID:J
```
两套更新系统并存：
1. 这个 `ProjectTKHotUpdateManager` 打 `10.10.13.10:8000`（开发机内网，肯定不通）；
2. `/pm/chn/NewRes/minres.json` 打我们的 mock（返回 `{}`，2 字节）。

`ProjectTKHotUpdateManager$2` 里用 `minresID` 与响应里的 id 比较决定是否下载，
我们回的 `{}` 解析不出 id，于是**每次都判定需要更新 → 重试 → 82 次循环**。

### 下一步（明确）
1. 反编译 `ProjectTKHotUpdateManager` 里处理 minres.json 的方法（`dealResponse`
   / `$2.run` 附近），列出它读取的 JSON 字段（`minresID`、文件列表等）；
2. 让 `RouteHttp` 的 `/pm/chn/NewRes/minres.json` 返回匹配这些字段的
   **"无更新"** 响应；
3. 如果仍有 `10.10.13.10:8000` 的请求超时阻塞，就在 `patch_so.py` 里把
   `TK_SDKManager::goCheckRes @0x1165ae0`（它走 JNI）的调用点跳过，
   或者把该 URL 字符串改写成 `127.0.0.1`。

## #71：`goCheckRes` patch 生效（资源循环消失），但场景仍未创建

### 本轮改动
`patch_so.py` 新增 `--no-rescheck-patch`（默认开启）：把
`TK_SDKManager::goCheckRes @0x1165ae0` 首条指令改成 `ret`。
依据：它走 JNI 触发
`ProjectTKHotUpdateManager.downResJson()`，而后者按 `hoturlminres =
baseUrl + "NewRes/minres.json"` 下载并在 `minresID` 对不上时用 Timer 重试；
APK 里已自带全部资源（`spine_emo` 等 30 个文件都在），增量更新可以整段跳过。

### 效果
```
minres 请求次数: 82 -> 0      ✓ 资源检查循环消失
```
（这是实打实的进展：之前客户端 100% 卡在这。）

### 但仍未进场景
```
pid 存活, logcat "go to :" = 0, [net] cmd = 0
Metal:      cocos 报 `Failed to link program: 61` + OpenGL error 0x0501
SwiftShader: GL 错误归零，但日志停在 `skeletonData++:spine_emo`（资源加载中），
             等了 135 秒仍未继续 —— 软件渲染太慢，不适合迭代
```
资源本身存在（APK 内 `assets/resources-iphonehd/spine_emo/` 有 30 个文件），
所以不是缺文件。

### 下一步（具体）
1. **回 Metal**，hook `TK_SceneLoginBackground::scene` 的**调用者**：
   ```bash
   grep -nE "bl[ \t]+1e4cc4c" /tmp/libgame_dis.txt   # 谁创建登录场景
   ```
   看是谁在什么条件下调它 —— 场景不建，说明那个调用点没被执行；
2. 同时 hook `cocos2d::CCTextureCache::addImageAsync` / `CCSpriteFrameCache`
   看资源加载是否真的完成（`spine_emo` 日志之后没有任何输出，可疑）；
3. 若确认卡在 GL program 链接（Metal 特有），试 `-gpu guest` 或
   换一个更老的 AVD 系统镜像验证是否与渲染器版本有关。

## #72：启动检查层找到了（`PM_LayerGameStartCheck` + `TK_MessageBox3`），但 patch 不掉

### 关键发现：客户端建的第一个场景不是登录，而是启动检查
spawn 探针（Metal，`-gpu guest`）抓到 onEnter 序列：
```
CCScene::create -> runWithScene -> CCNode::onEnter <CCScene>
  -> PM_LayerGameStartCheck      ← 启动检查层
  -> TK_MessageBox3              ← 模态提示框，流程停在这里
```
`PM_LayerGameStartCheck` 的符号很直白：
```
CheckOver() / CheckPermission() / CheckPrivacy()
onButtonClick1..3 / onControlButton1..4
```
`CheckPrivacy` 读 `CCUserDefault` 的 **"PrivacyAgreed"**（字符串 @0x239f830），
`CheckPermission` 调 `OCandCppHelper::isPermissionGranted()`。

### 三个尝试，都没过
1. **写偏好文件**：往
   `/data/data/net.crimoon.pm.quickgame/shared_prefs/Cocos2dxPrefsFile.xml`
   插入 `<boolean name="PrivacyAgreed" value="true"/>` —— 写入成功（grep 到 1 条），
   但提示框照旧。
2. **patch `CheckPermission @0x1576d0c`**（它返回 bool，反汇编里能看到 `uxtb w20,w0`）
   → `mov w0,#1; ret`，已确认写进 so，仍然弹框。
3. **patch `CheckPrivacy @0x1576df0`** 同上 → 仍然弹框。

### 所以 `TK_MessageBox3` 的触发源不是这两个检查
三条路都堵住，说明提示框是**别处**弹的（可能是权限系统的回调、
或者 GameStartCheck 里另一条分支）。`spine_emo` 加载失败（`num:0`）也可能
是它弹框的原因 —— Metal 下 `Failed to link program: 61` 会让演示动画的
渲染器初始化失败。

### 下一步（具体）
1. `grep -nE "bl[ \t]+[0-9a-f]+ <_ZN14TK_MessageBox36create" /tmp/libgame_dis.txt`
   → 找所有弹框调用点，对照它们在哪个函数里，看哪个属于启动路径；
2. 同时给 `TK_MessageBox3::create/init` 下断点，打印调用者的返回地址
   （frida `Thread.backtrace`），直接拿到"谁弹的框"；
3. 若确认是 `spine_emo` 渲染失败引起，那就把该演示动画的加载点跳过
   （Metal 下 GL 链接失败是环境限制，SwiftShader 又太慢）。

## #73：弹框来源锁定到 `PM_LayerGameStartCheck::init`，但绕过后仍卡住

### 诊断工具先修好
`/tmp/pkq-venv` 的 frida 导入失败（Python 3.14 环境损坏）。重建为
`/tmp/pkq-venv2`（frida 16.7.19）。**后续所有 frida 脚本请用 venv2。**

### 弹框来源（frida backtrace，spawn 模式）
```
TK_MessageBox3::ctor bt = libgame.so+1576eb8  +1576b8c  +1576c20  +1576c14
```
`0x1576eb8` 落在：
```
PM_LayerGameStartCheck::init(bool) @0x1576e74
  1576e84  uxtb w21, w1                  ; 参数
  1576e88  bl CCLayer::init()            ; 返回 w0
  1576e8c  uxtb w20, w0
  1576e90  cbnz w20, 0x1576ea8           ; 成功才继续建 UI
  ...
  1576eb4  bl NSGameHelper::createDisableTouchLayer   ; 全屏遮罩
  1576eb8  ← MessageBox3::ctor 的返回点
  1576ed0  "onPrivacyPolicyClicked" @0x239f840
  1576edc  bl PM_LayerCCBWindow::AddMenuEvent          ; 绑定同意按钮
```
所以这就是**隐私政策 + 权限确认界面**，且它是 cocos 层遮罩（`adb tap` 点不到，
`uiautomator` 也看不到），必须 patch。

### 试过的两种 patch
| 做法 | 结果 |
|---|---|
| `CheckPermission @0x1576d0c` → `mov w0,#1; ret` | 仍弹框 |
| `CheckPrivacy @0x1576df0` → 同上 | 仍弹框 |
| **`0x1576e90` 的 `cbnz` → nop**（走"CCLayer::init 失败"分支，整段 UI 不建） | **不弹框了，但流程也不再推进**（goto 仍为 0） |

第三种说明：把整个 `init` 的 UI 部分砍掉之后，没有人去调 `CheckOver()`，
启动检查层变成空壳，流程照样停住。

### 顺带确认：签名校验是真的
用**只含地址 patch** 的 so（`--no-auto-login-patch --no-startcheck-patch
--no-rescheck-patch --no-login-patch`）配**重签过的 APK** → 进程直接死
（无 tombstone、无 cocos 日志）。配上原版 APK 的同一份 so 则能跑。
→ **改 APK 签名必死，与我们的 patch 无关**，dex 路线彻底关闭。

### 下一步（明确）
不是"跳过 UI"，而是"**替它完成检查**"：
1. 先撤回 `0x1576e90` 的 nop（保留弹框代码路径）；
2. 在 `init(bool)` 的 `AddMenuEvent` 之后（或 `CheckOver` 的入口）打点，
   确认 `CheckOver @0x1576c4c` 需要什么前置状态；
3. 直接把 `CheckOver` 的**首个判断** patch 成"通过"，让启动检查自己走完，
   而不是把整段 UI 砍掉 —— 后者会让层变成空壳。

## #74：启动检查能走完 `CheckOver` 了，但场景构造因 SDKManager 半成品而中断

### 落地的两个 patch（`patch_so.py`，默认开启）
1. **`PM_LayerGameStartCheck::init @0x1576e74` → `CheckOver(); return true`**
   把整段隐私弹框（`createDisableTouchLayer` + `TK_MessageBox3` +
   `AddMenuEvent("onPrivacyPolicyClicked")`）换成直接完成检查。
   验证（frida spawn）：`create` / `init` / `CheckOver` 三个都被调用到。
2. **`CheckOver @0x1576c54` → `b 0x1576c6c`**
   跳过 `TK_SDKManager` 的虚调用（vtable+0x148 取登录状态）。那个调用在我们
   流程里返回垃圾，会让分支走错。跳过它 = 强制"未登录 → `PM_LayerStart`"。

### 但 `PM_LayerStart::scene()` 内部中断
诊断序列（frida spawn）：
```
CALL CCScene::create
CALL CheckOver
CALL PM_LayerStart::scene
CALL CCScene::create        ← scene() 内部又建了一个 CCScene
（没有 CALL replaceScene）   ← 说明 scene() 没返回
```
所以 `PM_LayerStart::scene()` 在构造场景层时崩掉（`replaceScene` 那一步没到）。
这与之前 `TK_SceneLoginBackground::scene()` 崩在 `0xd0` 是**同一类问题**：
场景构造函数会读 `TK_SDKManager` 的成员/虚表，而该对象在我们流程里只是
**半成品**（`getInstance` 会懒创建 96 字节对象，但构造函数里的 JNI 调用
拿不到 Java 侧状态）。

### 下一步（具体）
1. 反汇编 `TK_SDKManager::TK_SDKManager() @0x1165xxx`，找出它内部对
   `JavaCppHelper` / JNI 的依赖点，把那些调用 patch 成跳过（让对象至少
   字段可用而不是半构造）；
2. 或者更省事：给 `PM_LayerStart::scene()` 里的层构造换成
   `TK_SceneLoginBackground::scene()`（登录场景依赖更少，之前崩在 0xd0
   也是同一个 SDKManager 问题，同样需要先修构造函数）；
3. 无论哪条，**先让 `TK_SDKManager` 能安全构造**是当前的关键路径 ——
   它同时卡住 `PM_LayerStart`、`TK_SceneLoginBackground` 和
   `createSlectGer` 三条链路。

## #75：SDKManager 其实构造正常 —— 撤回「半构造」假设

### 直接读对象（frida attach）
```
instance = 0x7666d7c2c0
vtable   = 0x755bd4d360          ← 有效
obj+0x18 = 0x0                    ← ★ login layer 为空
obj+0xd0 = 0x7cfb000000060106     ← 垃圾值（未初始化字段）
obj+0xd8 = 0x0
obj+0x148= 0x0
vt+0xd8  = 0x755a5b6238           ← 虚表项有效，不是 null
```
再反汇编 `TK_SDKManager::TK_SDKManager() @0x1165348`：里面**没有任何 JNI 调用**
（只有 `CCObject` 基类构造 + std::string 初始化 + `getServerType()`）。

**所以「SDKManager 半构造」这个假设要撤回**：对象和 vtable 都是好的，
真正为空的是 **`+0x18`（login layer）** —— 那是 `TK_LayerFirstLogin` 实例，
只在登录场景创建时才被赋值。

### 这带来一个必须记下的隐患
我们现有的 patch（`cs_version` / `goLogin2` / `SceneLoginBackground::onEnter`）
都会执行：
```
ldr x0, [inst, #0x18]     ; 取 layer
bl onLoginWithPath(layer, ...)
```
**当前 `+0x18` 恒为 0**，也就是这些 patch 实际传的是 `nullptr`。它们没让进程崩
（因为还没走到），但一旦走到就会崩 —— 这是下一个必踩的坑。

### 新的确切卡点：`scene()` 成功返回，但 `replaceScene` 没被调用
spawn 探针（hook `PM_LayerStart::scene` 的 onLeave + `CCDirector::replaceScene`）：
```
hooked
PM_LayerStart::scene entered
scene returned 0x76c6c86270        ← 返回有效指针
（没有 replaceScene 调用）
```
`CheckOver` 的对应代码是：
```
1576c80: bl PM_LayerStart::scene
1576c84: mov x1, x0
1576c88: mov x0, x19        ; x19 = CCDirector::sharedDirector() 的返回值
1576c8c: bl replaceScene
```
返回有效、却走不到 `bl replaceScene`，说明 `x19`（director）在这一步之前就被
破坏了，或者我们那条 `b 0x1576c6c` 的 patch 让 `x19` 从未被正确赋值
（原代码在 `0x1576c78` 才 `mov x19, x0`，而我们从 `0x1576c54` 直接跳到
`0x1576c6c`，跳过了它前面的 `bl sharedDirector`）。

### 下一步（非常具体）
1. 先验证 `0x1576c6c` 真的是 `bl CCDirector::sharedDirector`（若不是，就是我跳错了位置）；
2. 把 CheckOver 的 patch 改成**只跳过 SDK 查询、但保留 `x19` 赋值**：
   在 `0x1576c54` 处放 `b 0x1576c78`（跳到 `bl sharedDirector` 之前那条）
   而不是 `0x1576c6c`；
3. 同时准备好 layer 的兜底：如果 `[inst+0x18]` 为空，就先调
   `TK_LayerFirstLogin` 的创建入口（或跳过 `onLoginWithPath` 直接调
   `cs_account_login`），避免下一步踩 null。

## #76：CheckOver 被我们调得太早 —— 场景还没 run

### 精确定位：`cbz` 跳走了
hook `CheckOver` 内部三个位置：
```
at 0x1576c6c (bl sharedDirector)
at 0x1576c70 (ldr running scene)
JUMPED to 0x1576cd4            ← running scene 为 null，走 "跳过切换" 分支
```
`0x1576c70: ldr x0, [x0, #0xb0]` + `0x1576c74: cbz x0, 0x1576cd4`。
`+0xb0` 是 cocos 的 running scene，而 `CheckOver` 是在
`PM_LayerGameStartCheck::init()` 里被我们调起来的 —— 那一刻 cocos 还没
`runWithScene`，所以 `+0xb0 == 0`，直接跳到"不切场景"分支。

### 试过 `nop` 那个守卫 —— 立刻崩
把 `0x1576c74` 改成 nop 后进程直接死（pid 为空）。
所以那个 `cbz` 是**有意义的保护**：场景没 run 就 `replaceScene`
会让 cocos 崩。**已从 patch 集里移除**（代码里留了注释说明原因）。

### `CheckOver` 没有静态调用者
```bash
grep -nE "(bl|b)\s+[0-9a-f]+ <_ZN22PM_LayerGameStartCheck9CheckOverEv>" libgame_dis.txt
# 无结果
```
它是通过**按钮回调**（`onButtonClick1/2/3` / `onControlButton1..4`）或虚表触发的。
原版流程是「用户点同意 → CheckOver」，而我们 patch 掉弹框之后，
就**没有任何东西再去调它**了 —— 这正是 #73 里"跳过 UI 后流程不推进"的真正原因。

### 下一步（两条具体路径）
1. **找延迟调用点**：`PM_LayerGameStartCheck` 是否有 `update(float)` 或
   `onEnter`（符号表里没有 onEnter，但可能有 `update`），在那里判断
   `+0xb0 != 0` 后再调一次 `CheckOver`；
2. **或者用 cocos 的调度器**：在 `init` 里用
   `CCDirector::sharedDirector()->getScheduler()->scheduleSelector(...)`
   安排一帧后调 CheckOver —— 需要写一小段 stub，但只调一次即可。
   （`CCScheduler::scheduleSelector` 有导出符号，可以照 `emit_*` 的方式生成 stub。）

## #77：补上第二个 `setServerIP` 崩溃点；`tick → CheckOver` 生效但场景栈变空

### 找到 `tick`（每帧回调），用它解决「CheckOver 调太早」
`PM_LayerGameStartCheck::tick(float) @0x1577094` —— 每帧调用，此时 cocos 已经
`runWithScene`（`+0xb0` 有值）。patch 成 `bl CheckOver; ret`：
场景切走后这个层不再 tick，所以只会触发一次。
（`init` 里的 CheckOver 调用保留，它在早期会被 `+0xb0 == null` 的守卫挡掉，无害。）

### 第二个 `setServerIP` 崩溃点（tombstone_33 指出）
```bash
grep -n "0x1129e34 <...setServerIP" libgame_dis.txt
# 3345313: 1d0524c   ← 新发现
# 3346772: 1d068e0   ← 早已 patch
```
`0x1d0524c` 在 `TK_LayerFirstLogin::setDefaultServerInfo @0x1d05234`：
```
1d05244: ldr x0, [x19, #0x1c8]    ; 成员，未初始化
1d05248: ldr x0, [x0,  #0x30]     ; 再解引用 → null
1d0524c: bl setServerIP(x0)       ; strlen(null) → SIGSEGV fault -24
```
同样改成 `bl getServerIP` + nop 填空（`patch_so.py` 里新增一条）。

### 当前状态
```
pid 存活（8859），无新 tombstone
running scene = null, next = null      ← 场景栈是空的
[net] cmd=0x... = 0
```
两处 setServerIP 都修了、`tick→CheckOver` 也生效了，但 running scene 变成 null：
说明 `replaceScene` 执行过（旧场景被销毁），而新场景没留下来
（`PM_LayerStart::scene()` 生成的对象可能创建失败，或随后被销毁）。

### 下一步（具体）
1. 用 spawn 探针 hook `CCDirector::replaceScene` 的 onLeave，读 `+0xb0` 和 `+0xb8`，
   确认 replaceScene 是被"立即切换"还是"排队到下一帧"（cocos 有 `m_pNextScene` 机制）；
2. 如果 `+0xb8` 被设了但 `drawScene` 里的 `setNextScene` 没跑，那就是
   `drawScene` 的调用链断了 —— 这与 #67 那条「`m_pNextScene` 为空导致场景不激活」
   是同一处机制，可以直接复用当时的分析；
3. 同时确认 `PM_LayerStart::scene()` 返回的对象在 `replaceScene` 之后是否被 release
   （引用计数问题会让新场景立刻销毁）。

## #78：★ 重新评估后转向「让 SDK 真正成功」—— DNS 劫持打通了 SDK 请求

### 止损评估结论（连续三轮 #75–#77 无里程碑进展）
继续 patch native 是**逐层填坑**（每修一个就露出下一个），因为原版流程里
native 到处依赖「SDK 已初始化」这个前提。所以换方向：**不再绕过 SDK，
而是让它真正初始化成功**。SDK 走的是 Java 层 HTTP，只要能连上我们的 mock
就不用改 dex（改 dex 会触发签名校验，已再次确认）。

### 再次确认签名校验（这次用的是完全未 patch 的原版 so）
```
重签 APK + 原版 libgame.so (md5 45a368b9…)  -> 进程直接死，pid 为空
```
所以「重签即死」与我们的 patch 无关，**dex 路线确定关闭**。

### 关键发现：SDK 从来没连上我们，因为 DNS 解析失败
```
E BaseLib ExU: java.net.UnknownHostException: Unable to resolve host "sdkapi00…
```
之前一直用 `iptables DNAT 80 -> 127.0.0.1:12380` 劫持 HTTP，但 **DNAT 只在
TCP 连接时生效**，名字解析失败就根本没有连接。

**解法**：`tools/fake_dns.py`（对所有 A 查询返回 127.0.0.1）+ 设备上
```bash
adb shell "iptables -t nat -A OUTPUT -p udp --dport 53 \
    --to-destination 10.0.2.2:15353 -j DNAT"
```
（5353 被 adb 自己占用，所以用 15353。）

验证：
```bash
adb shell "ping -c1 sdkapi00.sdk.quicksdk.net"
# PING sdkapi00.sdk.quicksdk.net (127.0.0.1)  ✓
```

### 效果：SDK 的请求终于打到我们的 gateway
```
[http] POST /v1/system/init -> 200
[http] POST /v1/api/init    -> 200
```
`UnknownHostException` 消失，`SocketTimeoutException` 从刷屏降到 3 次。

### 但仍未进场景
`running scene` 仍是 null，那 3 次超时说明还有别的主机/端口没被覆盖。
下一步：从 logcat 把剩下 3 次超时的目标 host:port 抓出来（`failed to connect
to …`），补上对应的 reverse 或 DNAT 规则。

## #79：DNS 通了，但 SDK 的响应格式不对 —— 已按 `ApiResult` 的真实读法修正

### 反编译证据（`com/quicksdk/net/ApiResult.smali`）
```
.method ...a(JSONObject)
    const-string v1, "result"
    invoke-virtual {p1, v1}, Lorg/json/JSONObject;->getBoolean(Ljava/lang/String;)Z
    ...
    const-string v1, "error"
    invoke-virtual {p1, v1}, Lorg/json/JSONObject;->getJSONObject(Ljava/lang/String;)Lorg/json/JSONObject;
```
也就是说 SDK 期望的是：
```json
{"result": true, "error": {}}
```
- `getBoolean("result")` 对**数字**会抛 JSONException（我们原来返回 `"result":0`）；
- `getJSONObject("error")` 在字段**缺失**时也会抛。

`Connect$10` 里还能看到它随后读 `error.message` / `error.id` 来决定错误分支。

### 已修正
`src/main.cpp` 的 `/v1/*` 兜底从 `{"result":0}` 改成
```json
{"result":true,"error":{}}
```
（15 -> 22 字节，`self-test` 仍全过。）

### 但 SDK 仍然 `init failed:net erro`
```
D channel.quickgame: init
E channel.quickgame: init failed:net erro
```
而 gateway 这段时间只收到了：
```
POST /v1/api/init   -> 200   (多次)
POST /v1/system/init -> 200
```
**没有看到 SDK 自己的 sdkapi 请求**（也没有 404）。结合 DNS 已确认解析到
127.0.0.1、`adb reverse` 四条都在，说明 SDK 的那个请求**根本没发出来**，
或者发到了一个我们不认识的端口。

### 下一步（具体）
1. 把 gateway 的请求日志扩大到**所有端口**（现在是 80/11010/12380 三个
   HTTP 监听），并临时加一条 `iptables -t nat -A OUTPUT -p tcp -j LOG` 看
   SDK 到底连哪；
2. 或者直接在 `Connect$10.run` 里用 frida hook `HttpURLConnection.connect`
   打印 URL —— 这是最直接的办法（frida 仅用于诊断）；
3. 如果确认 SDK 根本不需要网络就能"初始化成功"（比如它只看本地配置），
   那就该把 `QGManager.init` 的失败分支也 patch 掉（但那是 dex，改不了）——
   所以更可能还是响应格式问题，值得把 `system/init` 的响应也补成同样的
   `{"result":true,"error":{}}` 结构再试。

## #80：frida 抓到 SDK 的真实请求 —— 响应格式已完全对齐，但仍报 net erro

### frida hook `java.net.URL.openConnection`（spawn 模式）
```
http://sdkapi00.sdk.quicksdk.net/v1/api/init                         ← SDK 自己的 init
http://configcdn.quicksdk.net/53752059781200865378427066764600/134.html
http://serverip.sdk.quicksdk.net/53752059781200865378427066764600-134.html
http://sdk.api.oaid.wocloud.cn/stat?sv=10012&av=9.7.1&…
https://toblog.ctobsnssdk.com/service/2/device_register/?aid=…
```
**结论：SDK 请求的就是我们 gateway 已经在处理的 `/v1/api/init`**，不是什么未知端口。
（`configcdn` / `serverip` 那两个 404 是实名与服务器列表配置，与 init 无关。）

### 响应格式已按 `ApiResult` 三处读法补全
```smali
getBoolean("result")        -> 必须是 boolean
getJSONObject("error")      -> 必须存在
getJSONArray/Object/String("data")  -> 三者有 try/catch 链，存在即可
```
`curl -D-` 验证我们的响应：
```
HTTP/1.1 200 OK
Content-Type: application/json; charset=utf-8
Content-Length: 36

{"result":true,"error":{},"data":{}}
```

### 但 SDK 仍然 `init failed:net erro`
`net erro` 是 `Connect$10.run` 里 catch 的默认文案，说明**某处仍抛异常**。
响应体/头都对，所以异常不在解析我们的响应这一步，更可能是：
1. `Connect$10` 在 `getResult() == true` 之后还会读**别的字段**（比如
   `AppConfig` 里期望的某个配置），缺失就抛；
2. 或者 POST 的**请求体**里有参数被我们的 gateway 忽略，SDK 拿不到回显。

### 下一步（具体）
1. 反汇编 `Connect$10.run` 的**成功分支**（`getResult()` 为 true 之后那段），
   列出它继续读的字段；
2. 或者直接 hook `com.quicksdk.net.ApiResult` 的三个 getter，看哪一个抛异常
   （frida `Java.use('com.quicksdk.net.ApiResult')` + `getData`/`getResult`）；
3. 最快的验证：把 `/v1/api/init` 的响应换成 SDK 文档里常见的
   `{"result":true,"error":{},"data":{"xxx":...}}`，逐步加字段直到不再报错。

## #81：链路定位到「Java 层 DNS 没配」—— netd 的 resolver 是空的

### frida 抓到的真实请求（spawn 模式，hook `java.net.URL.openConnection`）
```
http://sdkapi00.sdk.quicksdk.net/v1/api/init                      ← SDK init 真的打这里
http://configcdn.quicksdk.net/53752059781200865378427066764600/134.html
http://serverip.sdk.quicksdk.net/53752059781200865378427066764600-134.html
http://sdk.api.oaid.wocloud.cn/stat?sv=10012&…
```
所以 SDK 用的就是 `/v1/api/init`，**不是未知端口**。之前「请求没发出来」的猜测撤回。

### 响应格式已按 `ApiResult` 补全（三个字段都必需）
```smali
getBoolean("result")               -> 必须是 boolean（数字会抛）
getJSONObject("error")             -> 必须存在
getJSONArray/Object/String("data") -> 有 try/catch 链，存在即可
```
现在 `/v1/*` 返回：
```json
{"result":true,"error":{},"data":{}}
```
`curl -D-` 验证头与长度都正常（36 字节，`application/json; charset=utf-8`）。

### 真正的阻塞：Java 层的 DNS 是空的
```
adb shell "cmd netd resolver getnetdns 100"   -> 空
adb shell "ndc resolver setnetdns 100 '' 10.0.2.3 8.8.8.8"
    -> 500 0 Command not recognized        ← Android 12 不再支持该 ndc 语法
```
而 **libc 侧是通的**（`ping serverip.sdk.quicksdk.net` → 127.0.0.1，因为
`net.dns1` + `iptables DNAT udp/53` 对 libc 有效），**Java 走 netd，看不到这些配置**。

所以这一轮 `init failed:net erro` 的异常栈是
`java.net.UnknownHostException: Unable to resolve host "serverip.sdk.quicksdk.net"`。

### 下一步（具体）
1. 用 Android 12 支持的方式配 netd DNS：`cmd netd resolver setnetdns`（不带 ndc 前缀，
   参数顺序 `<netId> <domains> <dns1> [dns2]`），或直接
   `adb shell settings put global private_dns_mode off` + 重启网络让 DHCP 下发；
2. 也可以绕开：让 fake_dns 监听 **53** 端口并在 `iptables` 里把 udp/53 REDIRECT 到
   本机（现在是 DNAT 到 10.0.2.2:15353，只对 libc 生效，因为 netd 自己发查询时
   走的是它自己的 socket）；
3. 修好后重跑，观察 `channel.quickgame: init` 后是否不再出现 `net erro`。

## #82：★ SDK 初始化成功了！（`init successed`）

### 突破：DNS 必须用「真实解析 + DNAT 80」，不能劫持 53
这一轮试出来的关键是：**不要劫持 DNS**。
```
# 错误做法（之前几轮）：iptables DNAT udp/53 -> 10.0.2.2:15353
#   netd 的 socket 带 SO_MARK，DNAT 后报 EPERM：
#   resolv: send_dg: send: : Operation not permitted
#   resolv: res_nsend: used send_dg 0 terrno: 1

# 正确做法：让 DNS 正常解析（10.0.2.3），只在 TCP 层劫持 80
iptables -t nat -A OUTPUT -p tcp --dport 80 -j DNAT --to-destination 127.0.0.1:12380
```
`adb reboot` 后 DNS 自动恢复（`ping serverip.sdk.quicksdk.net` -> 106.75.17.3
真实 IP），此时 **SDK 能自己想清楚域名，再被 DNAT 到我们的 gateway**。

### 结果
```
D channel.quickgame: init
D channel.quickgame: init successed          ← ★ 第一次成功
UnknownHost = 0
[http] POST /v1/system/init -> 200
[http] POST /v1/api/init    -> 200
```
配合 #79 修好的 `ApiResult` 三个字段（`result`/`error`/`data`），SDK 终于认为
初始化成功。**M2 -> M3 的大门开了。**

### 但进程随后仍退出
`pid` 变空，`tombstone_34` 显示崩在 `0x1d068e0`（`setServerIP`）—— 但那是
push 之前的旧崩溃。重新 push `libgame_fix2.so`（md5 25d0499a…）后 SDK 依然
`init successed`，进程仍旧退出，需要看**新**的 tombstone 才能定位。

### 下一步
1. 抓新 tombstone（`ls -lt /data/tombstones`）确认崩溃点；
2. 如果仍在 `setServerIP`，说明还有**第三个**调用点（目前 grep 只找到两个，
   都在 patch 里），可以用 `frida` 在 `SocketClient::setServerIP` 下断点抓 backtrace；
3. 注意 `adb reboot` 会把 `/data/app/**/libgame.so` 恢复成 APK 里的原版，
   **每次 reboot 后必须重新 push patch 过的 so**（本轮就踩了这个坑，
   一度以为 patch 失效）。

### 环境要点（记住）
```
每次 adb reboot 后：
  bash tools/restart_env.sh            # root / frida / dns props / reverse
  adb push build/libgame_fix2.so ...   # ★ so 会被恢复，必须重推
  adb shell "iptables -t nat -A OUTPUT -p tcp --dport 80 \
      -j DNAT --to-destination 127.0.0.1:12380"
  # 不要碰 53 端口
```

## #83：★ M2 达成 —— SDK 成功后客户端真的连上了游戏服

### 证据
`/tmp/pkq_srv.log` 里累计 **6217 条** `cmd=0x…`，其中一次会话里能看到：
```
[net] cmd=0x27d9 in=0B           cs_battle_progress
[net] cmd=0x2969 in=0B           cs_item_bag
[net] cmd=0x2979 in=16B          cs_item_use
[net] cmd=0x28b0 in=8B           cs_ger_detail
```
**这是历史上第一次由真客户端主动发出帧协议命令**（不是我们用脚本模拟）。
配合 `channel.quickgame: init successed`，说明「SDK 初始化 → 登录 → TCP 连接」
这条链走通过一次。

### 里程碑更新
```
M1 进程存活 + cocos 初始化           [已达成]
M2 连上自建 server（HTTP + TCP 帧）  [已达成]  ← 本轮
M3 登录场景 + cs_version/account_login [部分：命令能走，但流程还不稳定]
```

### 但 DNS 状态不稳定，init 有时成功有时失败
```
成功那次（01:03）：init successed，随后出现 4 条协议命令
失败那次（03:31）：init failed:net erro
                   resolv: res_nsend: used send_dg 0 terrno: 1   (EPERM)
```
同一份 so、同一套 iptables（只有 TCP/80 的 DNAT，**没有碰 53**）。

排查结果：
- `getenforce` = Enforcing，但 `dmesg` 里**没有** DNS 相关的 avc denied，
  所以 EPERM 不是 SELinux 拦的；
- libc 侧解析正常（`ping sdkapi00.sdk.quicksdk.net` -> 117.50.7.66）；
- `adb reboot` 后 netd 的 DNS 会恢复正常（这是已验证的）。

### 结论与下一步
EPERM 与「netd 的网络状态是否新鲜」有关，最可能是 Android 的
`NetworkPolicyManager` / socket 标记在长时间运行后失效。

**下一步（按成本）**：
1. **每轮跑客户端前先 `adb reboot`**（已验证有效，2 分钟），把 DNS 状态重置；
   写进 `restart_env.sh` 作为标准流程；
2. 或者试 `adb shell "cmd netd resolver flushdefaultif"` /
   `svc data disable && svc data enable` 让 resolver 重连（比 reboot 快）；
3. 一旦 DNS 稳定，`init successed` 就能稳定复现，接着就是用
   `tools/drive_client.py` 走完登录链（M3）。

## 2026-10-29 下午/晚：无 frida 完整登录链 + 角色创建 + 选精灵全部打通

### Java SDK 全链修复（FATAL=0 稳定）
- `/v1/api/init` 的 data 需 Gson **驼峰**字段：`productConfig`（21 字段全给）、`appAuthInfo`（appPackage 等）、`payTypes:[]`
  （`productconfig` 全小写解析成 null → `InitManager$1.onSuccess` NPE 三连）
- `QGManager$2` 的 "net erro" 分支来自 `QGSdkUtils.isNetworkAvailable()` → **`/gen_204` 也要 204**
- netd DNS 反复 EPERM 的治法：`setprop ctl.restart netd` 后补
  `ip route add default via 10.0.2.2 dev eth0 onlink table 98/99`（**onlink 必须**）

### gateway 新路由
- `/<productCode>[-]<channelType>.html` → `["http://127.0.0.1:12380"]`（QuickSDK serverip config，
  ApiRequest 把数组头插 API servers；realNameConfig 解析失败被吞无碍）
- `/v1/user/registerVisitor` → 完整 QGUserInfo（`userData.username/upwd ≥32 字符` 否则弹实名 UI；
  authToken 也 ≥32）→ LoginManager$2.onSuccess → QGCallBack.onSuccess
- `/userCenter/play/...` → stub HTML（404 会让 SDK abort）
- `GET /guest&devid=...` 路由条件要含 `path == "/guest"`（此前 404 导致拿不到 server_list）

### native patch（build_jni_login，替换 Java_ComSdkManager_login @0x111a7b0）
- 原 body 构造 CCArray/CCString 时第三条 CCString 从未初始化的 helper 上下文取值 → `__cxa_throw` → terminate → abort
- 新 stub 在 JNI 主线程：`JavaCppHelper::jstringTostring`（**成员函数**，this=getInstance()）×2 →
  running scene `getChildByTag(101)` → 非空则 `onLoginWithPath(layer,user,token)`
- 编码备忘：`LDR X1,[SP,#0x50]` = 0xF9402BE1（imm12=0x50/8=10，0xF9400000|10<<10|31<<5|1）；
  imm 位域为 bits[21:10] **直接值**（无 scale）；`add sp,sp,#0x80` = 0x910203FF
- `cs_version` 内 `TK_Message::showMessage`（0x1d067fc）已 nop —— socket 线程 JNI FindClass 失败会 abort

### 主线程调度技巧（frida 侧，绕开 JNI classloader 限制）
- `CCCallFunc::create(target, selector, 0)`：**SEL 按值传**（x1=函数地址，无需 alloc 间接）
- `CCNode::runAction(node, action)` 登记，**render 循环 tick 时才在主线程执行** —— cs_version 用它调度成功
- `TK_LayerFirstLogin` 在 running scene 的 tag=101 child（原 fallback 逻辑）

### 当前状态
- 无 frida：init → autoLogin → guest(loginquick) → ServerList → **需一次 tap**（「创建角色」→「确定」选精灵）
- 已验证：`cs_version/cs_account_login(148B)/cs_rolename_check/account_create/role_select_ger(5100 杰尼卡)`
  → 加载链命令群（0x4d59/4d5b/4d5d/5ea3/266a/4dbd）全通
- 卡点：选精灵后的场景过渡动画停住，主城未出现；需查 TK_SceneRoleSelect → 主城的
  replaceScene 链（可能又是 m_pNextScene 未激活 / 或需要继续 tap 剧情）
- 红包弹窗（游戏自身 cocos UI）每场景弹一次，挡视线但不阻塞协议

## 2026-10-30：完全自主的客户端登录链（fix11）+ 环境治本

### 治本：DNS 不再反复坏
根因三层，全部修掉并写进 `tools/restart_env.sh`：
1. netd 的 resolver 包带 `fwmark 0x10064`（netId 100），而 stock 规则要求 `iif lo`
   → 本地查询落到 `32000 unreachable`。补不带 iif 的规则指向有路由的 table 1015。
2. netd 会**负缓存** NODATA 几分钟，每次失败又喂一次缓存。
3. `sdkapi00.sdk.quicksdk.net` 走 CNAME，emulator resolver 有时返回 EAI_NODATA。
**结论**：设备 DNS 全部 DNAT 到 `tools/fake_dns.py`（A→127.0.0.1，AAAA→NXDOMAIN
以便回落到 A）。TCP/80 早已 DNAT 到 gateway，所以客户端只需要"某个地址"。
reboot 后跑 `tools/restart_env.sh` 即自动恢复（含 so md5 校验重推）。

### 关键 patch 组合（build/libgame_fix11.so）
```
--no-auto-login-patch   # 保留原生 cs_version（客户端自己发 0x300d）
（默认开）onEnter patch  # 带 cbz 保护，触发 onLoginWithPath → HTTP /guest
Java_ComSdkManager_login inline fallback
enterVersionLayer addChild tag 0 -> 101   # 让 tag101 查找生效
cs_version singleton destroys -> nop       # 防 UAF
TK_TextMgr::release -> nop                 # 防释放坏指针
cs_version showMessage -> nop              # 防 socket 线程 JNI abort
```
`patch_so.py` 新增 `--no-onenter-patch`，把 onEnter 与 cs_version 的开关拆开。

### 成果：客户端完全自主（无需 frida）
```
init successed → onEnter → onLoginWithPath → GET /guest 200
→ received server list → socket is new → setServerIP/Port
→ go to TK_SceneServerList
→ 客户端自己发 0x300d (cs_version) → 0x271d (rolename_check)
→ 客户端自己发 0x2711 (cs_account_login, 148B) → 86B 应答
```

### 当前卡点
`sc_account_login` 的 `flag2==1` 分支（`0x1d07cdc` → `TK_SceneLoading::create(false)`
+ `vtable+0x158` 调用）没有真正切换场景，场景仍停在 `TK_SceneLoginBackground`。
已确认：RTTI 检查通过（`vtable+0x78 == typeinfo`）、role 有 starter（flag2 应为 1）、
不崩溃。下一步查 `TK_SceneLoading::create` 之后的 `replaceScene` 路径，或改让服务器
回 flag2=0 走 `0x1d07a58`（弹消息 + `cs_role_info` + `cs_ger_info` + 选精灵）那条
已验证能跑完的路径。

### 2026-10-30 续：flag2=0 + 环境一键恢复

- `OnLogin` 的 flag2 改为恒 0：`flag2==1`（TK_SceneLoading 直通）会让场景停在登录背景，
  而 `flag2==0` 走 `showMessage + registerResponseObject(0x2776) + cs_role_info`，
  这条链之前已验证能跑到 `role_select_ger`。
- `restart_env.sh` 增加 `FORCE_NETD_RESTART=1`（清 netd 的 NODATA 负缓存），
  并把 netd 专用的 `ip rule`（fwmark 0x10064/0x64 → table 1015）移到 `ensure_dns`
  里，重启 netd 后立刻补，否则本地 DNS 查询会落到 unreachable 规则。
- 默认 `LOCAL_SO` 指向 `build/libgame_fix11.so`（当前最佳组合）。

**注意**：netd 重启后的 DNS 恢复在本机 emulator 上不稳定，`FORCE_NETD_RESTART=1`
跑完若仍报 `dns: STILL BROKEN`，直接 `adb reboot` 再跑一次 `tools/restart_env.sh`
（reboot 是唯一 100% 有效的清缓存方式）。

**下一步**：reboot → `tools/restart_env.sh` → 启动客户端（不要中途重启 server），
观察 `flag2=0` 链路是否走到 `cs_role_info(0x2775) → cs_ger_info → 选精灵 → PM_LayerCampaign`。

### 2026-10-30 续二：reboot 后全绿，卡点精确定位在 update_new 回调之后

reboot + `tools/restart_env.sh`（含 udp/53 DNAT、netd fwmark 规则、fix11 so）后
一次就达到：`init successed`、`EAI_NODATA=0`、`/guest 200`、
`received server list → socket is new → setServerIP:127.0.0.1 → setServerPort`。

然后 **卡在 `onHttpMsgRecv::333`（update_new 回调）**：

```
sendMainVersionCheck:http://127.0.0.1:11010/update_new?...
{"result":0,"type":"0",...}
updateType:0
The proto (10002) doesn't exist, unregist fail.   # sc_account_login
The proto (12302) doesn't exist, unregist fail.   # cs_version 应答
The proto (15202) doesn't exist, unregist fail.   # trSpecial 应答
The proto (10102) doesn't exist, unregist fail.   # 0x2776
The proto (10028) doesn't exist, unregist fail.
(之后 socket 永不 connect，gateway 无新 session)
```

**代码位置**：`TK_LayerFirstLogin::sendMainVersionCheck`，打印 `go to : TK_SceneServerList`
在 `0x1d08948`，随后：
- `NSGameHelper::getSrcType()` 与 `0x5c / 1 / 0x43 / 0x4a` 逐一比较，命中即 `b 0x1d08bc4`
  （该分支做 `createAccInfo()`）
- 都不命中则走 `0x1d089d8 TK_LayerFirstLogin::onLoginSuccess()`

**下一步**：
1. 确认 `updateType:0` 分支到底走了哪条（hook `0x1d08bc4` 与 `0x1d089d8`）；
   若 `getSrcType()` 命中 `1`（本渠道 channelType=134），应走 `createAccInfo`。
2. 查 `createAccInfo` 之后为什么没有 `SocketClient::connect`；`unregist fail`
   可能只是良性警告（注销不存在的 proto），真正的缺口在 `createAccInfo`
   的 `__dynamic_cast`（`0x1d08bf4`，对象 `this+0x1c8`）是否通过。
3. 若 `this+0x1c8` 的对象 RTTI 不匹配（`b.ne 0x1d08d80`）会走异常分支 ——
   这与此前 `TK_TextMgr` / `TK_ServerList` 的 RTTI 问题同源，可能同需 nop 或修数据。

### 2026-10-30 续三：真正根因 —— onEnter patch 整段替换吞掉了 UI 初始化

hook 结果（fix11，进程存活、HTTP 链正常）：
```
sendMainVersionCheck → updateType:0 → onVersionHttpMsgRecv → epilogue ret（正常，不是卡点）
BRANCH_onLoginSuccess 被调用 ✓
场景里：0 个 CCControlButton，TK_LayerFirstLogin 不在树中(tag101=0x0)，mgr+0x18=0x0
onClickServerList(NULL) → access violation @0x1c8
```

**结论**：`build_onenter_login` 覆盖 `TK_SceneLoginBackground::onEnter` 的前 11 条
指令后直接 `ret`，原 onEnter 里创建 CCB 按钮、注册 delegate、触发
`enterVersionLayer`（它才 addChild tag=101 的 layer）的代码**全部没执行**。
所以：
- HTTP 登录链能跑（patch 自己调 onLoginWithPath）
- 但**没有「进入游戏」按钮、没有 tag101 layer、mgr+0x18=0**
- 后续 `onClickServerList / cs_version / 选服` 无人触发

`updateType:0` 与 `TK_ServerList` 的 RTTI 检查（vtable+0x60/0x78）均已验证通过，
`0x1d09978` 是正常 epilogue —— 那条不是卡点。

**两条修法**：
- **A（推荐）** 把 onEnter patch 改成 trampoline：第 1 条指令改为 `b stub`，
  stub 里补执行原 `sub sp,sp,#0x20`、用静态标志保证 onLoginWithPath 只调一次，
  再 `b 0x1e4e6fc` 跳回原第 2 条 —— 这样原 UI 初始化保留，登录仍自动触发。
  需要一个**可执行的代码洞**（onEnter 函数尾部的对齐 padding）。
- **B** 回落 `--no-onenter-patch`（UI 完整、按钮可见、可点），转去修
  `SDKManager$5.onSuccess → login()` 那条 Java 链（此前 `access$000` 后没到 login）。

### 2026-10-30 续四：fake_dns 域名分流（修掉 443 ECONNREFUSED）+ goLogin 链查清

**fake_dns 改为分流**（`tools/fake_dns.py`）：
- 含 `.quicksdk.net / .quicksdp.net / .crimoon.net / quick.crimoon.net / .quickgame`
  → 127.0.0.1（配合下面的 DNAT 落到 gateway）
- 其余域名 → **原样转发 223.5.5.5**（真解析）
- 设备侧 tcp/80 DNAT 增加 `-d 127.0.0.1/32`，与 fake_dns 的输出**对称**，不再误伤
  走真实 IP 的 80 流量

修掉的实际错误：`java.net.ConnectException: Failed to connect to
and-api.ghzs.com/127.0.0.1:443 (ECONNREFUSED)` —— 此前 fake_dns 把所有域名都指到
127.0.0.1，游戏侧的风控/配置服务全部连不上。

验证（重启 netd 清缓存后一次通过）：
```
init successed; EAI_NODATA=0; ghzs@127.0.0.1 错误=0;
received server list → setServerIP/Port → go to TK_SceneServerList
```

**native 登录链已完整查清**（供后续选点）：
```
TK_LayerFirstLogin::onSdkLogin @0x1d03120
  → TK_SDKManager::goLogin @0x1161e94   (mgr->vptr[+0x40])
      → JNI CallStaticObjectMethod(CommonSdkManager.getInsance)   ; 名字 0x236fb28
      → JNI CallVoidMethod(instance, "gologin") ()V               ; 名字 0x236fb38
  → CommonSdkManager.gologin() = Handler.sendEmptyMessage(1)
  → handler msg=1 → toSDKPay(); toSDKLogin()
  → User.login(activity) → UserAdapter → loginSuccessed(...)
  → Connect.login(...) → SDKManager$5.onSuccess(UserInfo) → SDKManager.login(url, uid)
  → (JNI) CommonSdkManager.login → build_jni_login patch → onLoginWithPath → HTTP /guest
```
`goLogin2`(@0x1162054) 是 vtable[+0x48] 的**另一个**槽，与 `goLogin` 不同，别混。

**本轮还发现的两条 Java NPE**（System.err，均在 UI 初始化，不一定阻断）：
- `LoginActivity.checkUpdate(LoginActivity.java:90)` NPE
- `AccountLoginFragment.initBaseFram` NPE（`java.lang.Object java.ut...`）

**未解**：新 server 仍无新 TCP session —— 客户端到 ServerList 后没有 connect 触发者
（根因见上一节：onEnter patch 吞掉 UI/回调注册）。下一步按 A/B 二选一实施。

### 2026-10-30 续五：方案 A 落地 —— onEnter trampoline（build/libgame_fix12.so）

原 `TK_SceneLoginBackground::onEnter`（0x1e4e6f8，仅 112 字节、无尾部 padding）的核心是：
```
sub sp,sp,#0x20 / str x30 / stp x19,x20 / mov x20,x0
bl TK_LayerWindow::onEnter      ← 基类：UI 创建
bl CCNotificationCenter::...×2  ← 注册 2 个通知观察者（onReciveMessage 回调）
```
整段替换（fix6g..fix11）把这些全部吞掉，因此**没有按钮、没有 tag101 layer、回调不注册**。

**trampoline 实现**（`build_onenter_trampoline`）：
- 代码洞 `ONENTER_CAVE = 0x11B8178`：.text 里 `PM_KarosAirCraftTempleteD0Ev` 与
  `PM_AlubsBoatTempleteD0Ev` 之间的 4KB 对齐零填充（4084 字节）
- 原第 1 条改 `b cave`；cave 里复刻 `sub sp,sp,#0x20`（实现为 sub 0x50 / 末尾 add 0x30，
  净 -0x20）、保存 x0/x1/x2/x30、若 `mgr+0x18` 非空则调 `onLoginWithPath`、
  恢复寄存器、`b 0x1e4e6fc` **跳回原第 2 条** → 原 prologue/基类 onEnter/观察者注册
  全部照常执行
- 反汇编已逐条校验（cbz 落点 0x11b81a0、ADRP 指向 ACCOUNT_LITERAL 0x2370091、
  最终 `b 0x1e4e6fc`）

**`onHttpMsgRecv` 分支也查清了**（供下一轮）：
```
1e4dc44 CCLog("onHttpMsgRecv::333")
1e4dc50 ldr w0,[x21+0x40]  cmp #0xc8  → 200 走 1e4dcb4(JSON parse)，非 200 走错误路径
1e4dd1c..1e4dd20 asCString→atoi → [this+0x1e8]
1e4dd34 CCLog("updateType:")            ← updateType 日志的真实出处（在 onHttpMsgRecv 内）
1e4dd3c sub w0,#1  cmp #1  b.ls 1e4de54  ← updateType∈{1,2,3} → 1e4de54
1e4dd54 bl enterVersionLayer            ← 其余（含 0）→ 应调用
```
`updateType:0` 按代码**应当**走到 `1e4dd54`，但 logcat 没有
`Test TK_SceneLoginBackground::enterVersionLayer()` —— 待下轮用 frida hook
`0x1e4cd10 / 0x1e4dd54 / 0x1e4de54` 验证（本次验证被 `init failed` 的 DNS 抖动打断，
注意这是假阴性）。

### 2026-10-30 续六：探针脚本入仓 + 环境稳定性问题（重要）

**已入仓** `tools/frida_probe_scene_switch.py`：一次性 hook 四个点并自带
"重启 app → 等 pid → attach → 轮询 libgame.so 加载 → 装 hook" 的流程：
```
0x1e4cd10 enterVersionLayer     0x1d02674 TK_LayerFirstLogin::create
0x1f35c9c CCDirector::replaceScene（打印目标场景 RTTI 类名）
0x1e5de88 TK_ServerList::getInstance
```
两个已踩过的坑已内置：**必须等 libgame.so 加载**（`Process.findModuleByName` 轮询）、
**hook 必须在流程到达前装上**（脚本自己重启 app）。

**环境稳定性是本阶段最大的成本来源**，实测规律：
1. `setprop ctl.restart netd` 有时会把 resolver 配置彻底弄丢（所有域名 `unknown host`，
   连 DNAT 和 fake_dns 都在也没用）——此时**只能 reboot**。
2. 模拟器进程本身会挂（本轮 3 次），`pgrep -f qemu-system` 判断，用
   `$HOME/android-sdk/emulator/emulator -avd pkq -no-snapshot-save -no-audio` 重启。
3. 之后 `adb shell` 全挂（framework 卡死）也需要重启模拟器。
4. **`/tmp` 会被定期清理**：frida venv 已迁到 `~/pkq-venv`（frida 16.7.19），
   探针脚本一律放 `server/tools/`，不要再写 /tmp。
5. `restart_env.sh` 的 DNS 检查已改为探测 `sdkapi00.sdk.quicksdk.net`（此前测
   `baidu.com` 走 fake_dns 转发，在新模拟器上会误报 `STILL BROKEN`）。

**恢复一条命令**：
```
pgrep -f qemu-system || ($HOME/android-sdk/emulator/emulator -avd pkq -no-snapshot-save -no-audio &)
adb wait-for-device; adb root
cd server && bash tools/restart_env.sh          # 修 DNS/规则/推 fix12/reverse
adb shell "nohup /data/local/tmp/frida-server &"
~/pkq-venv/bin/python tools/frida_probe_scene_switch.py
```

### 2026-10-30 续七：★ 探针结论 —— 黑屏根因是 replaceScene 被换成裸 CCScene

`tools/frida_probe_scene_switch.py` 首次跑通，trace（fix12，无人工干预）：
```
> ServerList::getInstance
> replaceScene -> N7cocos2d7CCSceneE      ← 裸 CCScene（黑屏从这里开始）
> enterVersionLayer
> LayerFirstLogin::create                 ← ✓ create 确实执行了（方案 A 有效）
> replaceScene -> N7cocos2d7CCSceneE      ← 又被换成裸 CCScene
```

**三个确定结论**：
1. **方案 A（onEnter trampoline）有效** —— `enterVersionLayer` 与
   `TK_LayerFirstLogin::create` 都真实执行了（fix6g..fix11 从未走到）。
2. **黑屏根因**：`CCDirector::replaceScene` 被调用两次，目标都是**裸
   `cocos2d::CCScene`**，而不是 `TK_SceneServerList` 等有内容的场景。裸场景没有子节点
   → 黑屏，只剩 Android 层红包浮层。
3. 因此"场景树里没有 TK_LayerFirstLogin / mgr+0x18=0"不是 create 失败，而是
   **create 之后场景被换成了空场景**，layer 随旧场景一起被丢弃。

**下一步（已改好探针，待环境稳定后跑）**：探针的 `replaceScene` hook 已加
`Thread.backtrace(...).slice(0,6)` 打印 native 调用链，用来定位是谁传了裸 CCScene。
优先怀疑：`TK_SceneServerList::scene()` 失败回退、或 `PM_CampaignInterface`
相关 create 返回空。

### 2026-10-30 续八：★ backtrace 定位黑屏真因（PM_LayerGameStartCheck::CheckOver）

探针带 backtrace 后拿到调用链：
```
replaceScene -> 裸 CCScene  from 0x1576c90, 0x1576c90, 0x1f0dbe8, 0x1f0eba0, ...
replaceScene -> 裸 CCScene  from 0x1f1ae18, 0x1f1ae18          (CCCallFunc::execute 内)
```
`0x1576c8c` 的上下文（`PM_LayerGameStartCheck::CheckOver`）：
```
1576c6c  bl  CCDirector::sharedDirector
1576c70  ldr x0,[x0,#0xb0]           ; running scene
1576c74  cbz x0, 0x1576cd4           ; 无场景则跳过
1576c80  bl  PM_LayerStart::scene()  ; ← 返回裸 cocos2d::CCScene
1576c8c  bl  CCDirector::replaceScene(那个裸 scene)
```

**根因**：`PM_LayerStart::scene()` 返回的是**空 CCScene**，而它又是进入开始场景的
**唯一入口**。加上我们早前的 patch 把 `CheckOver` 挂到 `tick` 上（每帧调用），于是
**每帧都会把整个场景树换成空场景** → 黑屏、`TK_LayerFirstLogin`（稍后由
`enterVersionLayer` 创建）随之被丢弃、`mgr+0x18` 恒为 0。

**尝试与结论**：nop 掉 `0x1576c8c` 的 `replaceScene`（`libgame_fix13.so`）后
不再黑屏循环，但也**不进任何场景**（连 `go to : TK_SceneServerList` 都不再出现）——
证明这条 replaceScene 是必要入口。所以**不能 nop，要修 `PM_LayerStart::scene()`**。

**下一步**：反汇编 `PM_LayerStart::scene()`（`0x17fdb94`）看它为何返回空 scene
（大概率是 CCB 加载失败或某个成员为空导致提前 return 裸 scene），
修好后再验证 `Test TK_SceneLoginBackground::enterVersionLayer()` 与
`TK_LayerFirstLogin` 能否留在场景里。

### 2026-10-30 续九：`PM_LayerStart::scene()` 是正常的；tick 驱动才是抖动源

反汇编 `PM_LayerStart::scene()` @0x17fdb94：
```
bl CCScene::create()          ; x19 = 一个普通 CCScene
bl PM_LayerStart::create()    ; x1 = layer
blr [x19->vtable+0x158]       ; scene->addChild(layer)
return x19
```
**结论：返回裸 `CCScene` 是正常的** —— `PM_LayerStart` 是一个 **Layer**，挂在普通
`CCScene` 下。探针打印 `N7cocos2d7CCSceneE` 属误读（cocos 场景几乎都是 CCScene 容器）。

**真问题**：`CheckOver` 尾部 `replaceScene(PM_LayerStart::scene())` 是**正确**的，
但早前的 patch 把它挂到 `tick(float)` 上 → **每帧重建整个场景树** →
期间创建的 `TK_LayerFirstLogin` 立即被丢弃。

**已改**：`patch_so.py` 的 tick→CheckOver hook 改为 **opt-in**
（`--tick-checkover`，默认关闭），`init → CheckOver()` 的一次性调用保留
（`libgame_fix14.so`）。

**fix14 实测**：`init successed`，但**完全没有** `Test TK_...` / `go to :` 日志，
画面仍黑。说明去掉 tick 后 `PM_LayerGameStartCheck` 这一层根本没有被创建/驱动，
`CheckOver` 也就没跑过 —— 即 `init → CheckOver` 这条也依赖某个未满足的前提。

**下一步**：hook `PM_LayerGameStartCheck::init`(0x1576e74) 与 `CheckOver`(0x1576c54)
确认它们是否被调用；若没被调用，往回追是谁创建 `PM_LayerGameStartCheck`
（它应由 `PM_LayerStart`/启动场景创建），把断点前移到那一步。

### 2026-10-30 续十：fix14 下流程未到达登录场景（停在 cocos 初始化 / 进程被切到后台）

探针新增 hook（`PM_LayerGameStartCheck::init` / `CheckOver` /
`PM_PlatformManager::getInstance` / `PM_LayerStart::scene`）后跑 fix14：
- 四个 hook **全部零命中**
- logcat 只到 `cocos2d: GL supports ...` / `Failed to link program: 61`（已知良性 GL 限制），
  随后 `channel.quickgame: init successed`，**没有任何** `Test TK_` / `go to :` 记录
- 15:25:28 进程 `onPause` → `onStop`（Activity 被切到后台，进程仍存活 pid 不变）

即这一轮客户端**没有走到游戏逻辑**，所以 hook 零命中是"流程没到"，不是"函数没被调用"。
对比 fix12 曾稳定跑到 `enterVersionLayer` + `go to : TK_SceneServerList`，
差异只有"去掉 tick→CheckOver"与"不再 nop CheckOver 的 replaceScene"。

**下轮先做环境判据再下结论**：跑之前确认
`grep -c "Test TK_\|go to :"` 在 logcat 里 > 0，否则说明没进游戏逻辑，
任何 hook 零命中都不能当证据（本阶段已两次踩这个假阴性）。
若 fix14 确实进不去，就回退到 fix12（`LOCAL_SO=build/libgame_fix12.so`）作为对照基线，
在 fix12 上逐项加回/去掉 patch 做二分。

### 2026-10-30 续十一：对照实验结论 —— 流程跨 run 不稳定，是当前最大的验证障碍

同一探针、同一环境，两次运行结果不同：

| 运行 | 观测 |
|---|---|
| fix12（较早一次） | `ServerList::getInstance` → `replaceScene(from 0x1576c90)` → `enterVersionLayer` → `LayerFirstLogin::create` → `replaceScene` |
| fix12（本轮对照） | 只有 `ServerList::getInstance ×3`，**没有** `CheckOver`/`enterVersionLayer`/`replaceScene` |
| fix14 | 四个 hook 全零命中（logcat 无 `Test TK_`/`go to :`，进程随后 onPause/onStop） |

**结论**：`0x1576c90` 那个 backtrace 的返回地址确实落在 `CheckOver` 内（证明当时 CheckOver
被调用过），但本轮同样用 fix12 却没有再触发 —— 说明**流程推进依赖时序/环境**，
不是每次启动都能到达同一位置。因此：

1. 任何"hook 零命中"必须先证明流程到达（`grep -c "Test TK_\|go to :"` > 0）。
2. 单次运行的结果不足以判定 patch 的因果，需要同一 patch 多次运行 + 对照。
3. 目前**未验证**的假设：`tick→CheckOver` 是必要驱动还是抖动源（fix14 去掉后无法判定，
   因为 fix14 根本没进游戏逻辑）。

**下一步（按成本排序）**：
1. 先解决"能不能稳定进到登录场景"：连续 3 次启动，统计
   `grep -c "go to : TK_SceneServerList"` 的命中率；不稳定的主因怀疑是
   Activity 失焦（`onPause/onStop`）与 GL `Failed to link program: 61`。
2. 稳定后再做 fix12 vs fix14 的 A/B（同一 patch 各跑 3 次）。
3. 若 `tick→CheckOver` 确属必要，把它改成**一次性驱动**（tick hook 内静态标志），
   既保留驱动又避免每帧 replaceScene。

### 2026-10-30 续十二：★ fix12 是确定性的（3/3），frida 注入才是干扰源

不挂 frida，连续 3 次冷启动（fix12，同一环境）：
```
run1: init=successed  goTo=1  enterVersion=1
run2: init=successed  goTo=1  enterVersion=1
run3: init=successed  goTo=1  enterVersion=1
```
即 `go to : TK_SceneServerList` 与 `Test TK_SceneLoginBackground::enterVersionLayer()`
**每次都出现**。此前"探针零命中"的几次，是 **frida 注入 + replaceScene hook 里调用
`Thread.backtrace()` 改变了启动时序**导致的假阴性，不是 patch 或流程的问题。

**操作规则（此后遵守）**：
1. 判定流程是否推进，**只用 logcat 判据**（`grep -c "Test TK_"` /
   `grep -c "go to : TK_SceneServerList"`），不要用 hook 命中与否判断。
2. frida 只在需要读内存/调用函数时用，且**不要在高频函数（如 replaceScene、tick）
   里调用 `Thread.backtrace()`**，那会显著改变时序。
3. A/B 比较必须不挂 frida 跑 logcat 统计。

**当前状态（fix12，3/3 稳定）**：
```
init successed → go to : TK_SceneServerList → enterVersionLayer 执行
场景树 = TK_SceneLoginBackground，但其中 0 个 TK_LayerFirstLogin / 0 个 CCControlButton
```
即 `enterVersionLayer` 跑了、`create` 也跑过（此前 trace 证实），但 layer 不在
`TK_SceneLoginBackground` 的树里 —— 下一步要查 `create` 返回的 layer 被 addChild 到了
哪个父节点（我们 patch 成 tag=101 的那次 addChild），以及该父节点是否就是当前场景。

### 2026-10-30 续十三：frida 突然看不到 app 进程（attach 全部失败）—— 新的环境阻塞

现象（fix12，app 正常在跑并持续打日志）：
```
adb shell pidof net.crimoon.pm.quickgame   -> 9043       # 进程存在
adb shell ps -A | grep frida               -> root frida-server
adb shell id                               -> uid=0(root)
setenforce 0 已执行
frida get_usb_device().enumerate_processes() -> 107 个进程，**不含该 pid**，也不含任何 crimoon
dev.attach('net.crimoon.pm.quickgame')      -> ProcessNotFoundError
```
要点：**frida 能连上设备、能枚举其它进程，唯独看不到本 app**。本轮稍早还能正常
attach（pid 7089/6689/6174/…），是在我 `kill -9 frida-server` 重启之后开始失败的。
`adb root` 报 `adbd is already running as root`，frida-server 确实以 root 运行，
SELinux 已 permissive，仍无效。

**已排除**：不是 adb root 丢失、不是 SELinux、不是 app 未启动（9043 持续打日志）、
不是 frida-server 未运行（9369 root）。

**恢复手段（按顺序试）**：
1. `adb reboot` 后重跑 `tools/restart_env.sh`（历史上 reboot 能清掉这类奇怪状态）；
2. reboot 后**先**启动 frida-server、**再**启动 app；
3. 若仍不行，改用 `frida -U -f <pkg> --no-pause`（spawn 模式，历史上更稳）。

**重要**：在 frida 恢复之前，所有需要读内存/调用函数的验证都做不了。但**logcat 判据不受影响**
（本轮 3/3 命中率就是这样测出来的），所以可以先靠 logcat + patch A/B 推进。

### 2026-10-30 续十四：★ frida 看不到进程的真相 —— 只是 enumerate 不列出，attach(pid) 正常

上一节记的"frida 看不到 app"实际是**误判**，实测：
```
d.enumerate_processes()                      -> 120 个进程，不含 net.crimoon.pm.quickgame
d.attach(4541)                               -> OK      # 用 adb pidof 拿到的 pid
```
即 **frida 的枚举过滤掉了本包，但按 pid attach 完全正常**。
`tools/frida_probe_addchild.py` 已改为用 `adb shell pidof <pkg>` 解析 pid 后
`dev.attach(pid)`，不再依赖枚举或按名字 attach。

**操作规则**：本项目的所有 frida 脚本一律用
```
adb shell pidof net.crimoon.pm.quickgame  -> pid -> dev.attach(pid)
```
不要用 `dev.attach('<pkg>')` 或 `enumerate_processes()` 找进程。

**另一个坑**：`nohup python3 script.py > log` 时 Python 会缓冲 stdout，日志文件可能一直是
0 字节。要落盘观察必须用 `python3 -u`（或 `PYTHONUNBUFFERED=1`）。

**本轮已验证**：探针跑过的那次，logcat 里 `go to : TK_SceneServerList` 与 `Test TK_`
各命中 1 次 —— 说明 force-stop + am start + attach(pid) 这条链路可用，
只是输出因缓冲丢失，尚未看到 addChild 的 parent/scene 数据。

### 2026-10-30 续十五：addChild 的 parent ≠ running scene，但这属正常结构

用 `python3 -u` 跑 `tools/frida_probe_addchild.py`（附成功后数据）：
```
> addChild parent=0x7c546a6b20 child=0x7c646b8930 scene=0x7c346aaf50 same=false
```
**解读（重要，避免误判）**：cocos 的正常层级是
`CCScene → 某个 Layer(this) → 新 layer(child)`，所以 `parent` 本来就是中层 layer
而不是 scene，`same=false` **是预期结果，不是 bug**。这次 hook 恰好落在
`enterVersionLayer` 里 `this->addChild(layer, 0, 101)` 上，parent 就是那个 this。

**因此结论**：addChild 挂载点是合理的，layer 之所以"看不见"，不是挂错父节点，
而是**这整棵树所在的场景在此后又被 replaceScene 换掉**（trace 里两次
`replaceScene -> N7cocos2d7CCSceneE`）。

**剩余的真正问题**缩小为一个：为什么 `TK_SceneLoginBackground` 的场景被替换后，
`TK_LayerFirstLogin` 没有随之出现在新场景里。两种可能：
1. 替换发生在 addChild **之前**（则 layer 加到了已脱离的旧树上）；
2. 替换发生在 **之后**，但新场景 `PM_LayerStart::scene()` 只 addChild 了
   `PM_LayerStart` layer，登录 layer 自然不在其中 —— 也就是**流程走错了分支**：
   本该留在登录场景等 SDK 登录完成，却直接跳去了 `PM_LayerStart`。

结合早前 `CheckOver` 的判断（`TK_SDKManager` 登录态虚调用被 patch 成直接跳
"未登录 → PM_LayerStart"），**第 2 种可能性的证据更强**：我们为了让启动检查通过，
强行让它走"未登录"分支去 `PM_LayerStart`，而 `enterVersionLayer` 是登录场景的路径，
两条路径互相打架。

**下一步候选**：
- A. 让 `CheckOver` 走"已登录"分支（`cmp w0,#2` → 恒等），直接进
  `PM_LayerStart`，**不再经过** `TK_SceneLoginBackground` 的 SDK 登录 UI；
- B. 反过来，让登录场景流程完整走完（不跳 PM_LayerStart），靠我们已打通的
  自动登录链（`build_jni_login` → `onLoginWithPath` → `/guest`）推进。

A 更符合"客户端自主可控"（跳过整个 QuickSDK UI），且已经具备条件
（`goLogin` 链 + tag101 已验证）。建议下轮先试 A：改 `0x1576c68` 的
`b.eq 0x1576ca0`（已登录分支）为无条件 `b`。

### 2026-10-30 续十六：方案 A 被否决 —— `0x1576ca0` 分支创建的是彻底空的 CCScene

用户选了方案 A（强制走 `w0==2` 分支）。反汇编 `0x1576ca0` 后发现**必须撤回该方案**：
```
1576ca0  bl CCDirector::sharedDirector
1576ca4  ldr x0,[x0,#0xb0]        ; running scene
1576ca8  cbz x0, 0x1576cf0
1576cac  bl CCDirector::sharedDirector
1576cb4  bl CCScene::create()     ; ← 只创建一个空场景
1576cc0  bl CCDirector::replaceScene
1576cc4  mov w0,#0 ; ret
```
这个分支**只 replaceScene 一个空 `CCScene`，不 addChild 任何 layer** → 走它必然黑屏，
比现状更差。**结论：方案 A 放弃。**

两条分支的真实语义因此更清楚：
- `w0==2` → 空场景（占位/等待态）
- 否则（我们 patch 强制走的）→ `PM_LayerStart::scene()`
  = `CCScene::create()` + `addChild(PM_LayerStart::create())`

所以黑屏的直接嫌疑转移到 **`PM_LayerStart::create()` 是否返回 null**
（若返回 null，`addChild(null)` 后场景就是空的 → 黑屏，且完全符合观察）。

**待验证（探针已写好但运行超时未拿到数据）**：
```
Interceptor.attach(0x17FDAFC /* PM_LayerStart::create */, {onLeave: r => print(r)})
Interceptor.attach(0x1576C6C / 0x1576CA0)   // 确认实际走哪条分支
```
注意：frida 探针脚本整体运行时间在 400s 上限附近容易超时，**应把
`am force-stop` + `logcat -c` + attach 与观察窗口拆成两步**（先启动并 attach、
再单独等待读结果），或把观察窗口降到 45s。

### 2026-10-30 续十七：探针运行反复超时 —— 必须先解决"能不能稳定取到一次数据"

`tools/frida_probe_startlayer.py`（hook 两条 CheckOver 分支 + `PM_LayerStart::create`
返回值 + `scene()` 调用，50s 观察窗）写了两次、两次都超过工具超时（300s/400s），
**没拿到数据**。对照：`frida_probe_addchild.py`（70s 观察窗）那次 ~170s 成功。

差异可疑点：脚本里 `script.load()` 之后可能卡住（app 进程在观察窗内重启/崩溃时
`session.detach()` 会阻塞），以及 `logcat -c` 在设备忙时会拖很久。

**下轮先做基建，不要再直接跑业务探针**：
1. 给探针加**硬超时**：`signal.alarm(120)` 或 `threading.Timer` 强制 `os._exit(0)`，
   保证脚本一定在 2 分钟内退出并 flush 已有输出；
2. 输出**逐条 flush**（已做）并且**先 attach 再启动 app**（spawn 模式
   `frida -U -f <pkg>`），避免 attach 竞争；
3. 单手跑：`~/pkq-venv/bin/python -u tools/frida_probe_startlayer.py > /tmp/p.log 2>&1 &`
   然后单独 `sleep 90; tail /tmp/p.log`，把"启动"和"读取"彻底解耦
   （nohup 后台跑不会被工具超时杀掉）。

### 2026-10-30 续十八：★ 探针拿到数据 —— create 成功，但 CheckOver 走了两次、场景被建了两次

给探针加硬超时（`signal.alarm(100)` + `os._exit`）并**后台 detached 运行**后，
第一次稳定拿到数据：
```
attached
hooks ok
CheckOver arm=PM_LayerStart
PM_LayerStart::scene called
PM_LayerStart::create ret=0x7c546aa2a0      # 非 null
CheckOver arm=PM_LayerStart
PM_LayerStart::scene called
PM_LayerStart::create ret=0x7c546adec0      # 又一次，非 null
```

**两个硬结论**：
1. **`PM_LayerStart::create()` 成功，返回非 null** —— 黑屏**不是**它失败导致的。
   上一节"create 可能返回 null"的猜测**撤回**。
2. **`CheckOver` 的 `PM_LayerStart` 分支被执行了 2 次**，每次都会
   `replaceScene(PM_LayerStart::scene())` —— 即**整套场景树被创建并替换了两遍**。
   第二次替换会把第一次建立的树（包括期间挂上的任何 layer）整个丢弃。

这解释了此前所有观察：
- 场景类名是 `CCScene`（正常，PM_LayerStart 是 layer）
- `enterVersionLayer` / `LayerFirstLogin::create` 确实执行，但随旧树被丢弃
- 场景树里查不到 `TK_LayerFirstLogin`

**下一步（明确）**：找出 `PM_LayerGameStartCheck` 为什么被创建/驱动两次。两个方向：
- A. `init → CheckOver` 的 patch 若被两个不同实例各调用一次，就会出现两次；
  可把 patch 改成"进程内只执行一次"（用 cave 里的静态标志）验证；
- B. 也可能是 `SplashActivity` 重建导致两套场景。查 logcat 里
  `onCreate`/`onResume` 次数即可区分。

**基建已修好（重要，后续都靠它）**：
- 探针必须自带 `signal.alarm(100)` + `os._exit(0)` 硬超时；
- 必须 `nohup ... > /tmp/x.log 2>&1 &` 后台跑，另起一条命令 `sleep 75; cat` 读结果。
  这样彻底绕开工具 400s 超时。

### 2026-10-30 续十九：★ Activity 实际走向 —— SplashActivity → QuickSDK LoginActivity → ProjectTK

logcat 里的 Activity 启动序列（fix12，一次冷启动）：
```
START cmp=.../com.crimoon.common.SplashActivity
START cmp=.../com.quickgamesdk.activity.LoginActivity     ← QuickSDK 登录界面被拉起来了
START cmp=.../com.crimoon.common.ProjectTK                ← 游戏渲染 Activity
mResumedActivity: .../com.crimoon.common.ProjectTK        ← 最终在前台的是游戏
```
生命周期计数：`onCreate ×1`、`onResume ×2`、`onPause ×1`（channel.quickgame）。

**结论（修正假设 B）**：
- 不是"SplashActivity 被重建"，而是**流程中间确实拉起了一次
  `com.quickgamesdk.activity.LoginActivity`**，随后才进入 `ProjectTK`（游戏渲染层）。
- 最终前台是 `ProjectTK`，所以**黑屏不是被 SDK 登录界面盖住**，
  而是游戏自己的 cocos 场景没画出来。
- 但这解释了"`CheckOver` 走两次"：Activity 切换会让 cocos 的 scene 重新建立
  （`onResume ×2`）。

**下一步**：
1. 让流程**完全不拉起 `LoginActivity`**（Java 侧 `SDKManager.login` 之前就由
   `build_jni_login` 打通了 native 回调，登录 UI 其实不需要）。这是"黑屏 + 两次建场景"
   的共同上游，修掉它两个问题可能一起消失。
2. 具体做法候选：
   - patch Java 侧 `QGManager.login/LoginActivity` 的启动点（但**不能改 dex**——
     签名校验只允许改 so），所以要在 so 里阻止触发登录 Activity 的那次 JNI 调用；
   - 或让 `CommonSdkManager.gologin()` 直接走 success 回调路径（我们已 patch
     `Java_com_crimoon_common_CommonSdkManager_login`，可考虑同样处理
     `..._gologin`，让它立刻触发 `onLoginWithPath` 而不进 Java UI）。
3. 验证判据（纯 logcat，无需 frida）：`grep -c "quickgamesdk.activity.LoginActivity"`
   期望为 0，同时 `go to : TK_SceneServerList` 仍为 1。

### 2026-10-30 续二十：★ 场景树有实质内容，黑屏转向「渲染」而非「逻辑」

当前 running scene 的完整 dump（fix12，流程跑完后的稳定态）：
```
0|640x1223|N7cocos2d7CCSceneE
1|640x1223|23TK_SceneLoginBackground      ← 登录背景场景（12 字符类名）
2|640x1222|N7cocos2d7CCLayerE
4|1000x1000|CCSprite    (world=334,1185)
3|113x22|CCLabelTTF      (world=580,1186)
3|tag=0|146x22|CCLabelTTF
3|768x1600|CCSprite      (world=320,611)
7|256x256|CCSprite       (world=328,755)
6|811x663|CCSprite
6|418x418|CCSprite  ×2
```
即**场景树结构完整**：有 layer、有整屏 sprite（768x1600 背景）、有 4 个角色/装饰 sprite、
有 3 个 label（其中一个是版本号）。**逻辑层是活的**，不是空场景。

**因此黑屏的归因要改**：不再是"场景没建/被丢弃"，而是**有节点但没画出来**。
最可能的解释是渲染管线：
```
cocos2d: ERROR: Failed to link program: 61
OpenGL error 0x0501 in ... (GL_INVALID_VALUE)
```
此前把 `Failed to link program: 61` 标为"Metal 下良性"——**这个判断现在需要撤回/重审**：
若自定义 shader program 链接失败，所有依赖它的 sprite 都不会渲染 → 场景树完整但屏幕全黑，
与观察**完全一致**。

**下一步（新方向，优先级最高）**：
1. 确认黑屏是否渲染问题：截屏后统计非黑像素比例；若 > 0 说明部分能画，若 =0 则是渲染全挂。
2. 查 `Failed to link program: 61` 的具体 program（哪个 shader）以及失败原因
   （GLSL 版本/精度/attribute 不匹配）。`61` = `GL_LINK_STATUS` 相关错误码，
   `0x0501` = `GL_INVALID_VALUE`。
3. 若确认是 shader 链接失败，考虑：
   - 换模拟器 GPU 模式（`-gpu swiftshader_indirect` / `-gpu host`）——此前记录"不要换 GPU 模式"，
     但那是在"逻辑未通"阶段下的结论，现在要重审；
   - 或降低 GLES 版本 / 关闭自定义 shader 的 patch。

### 2026-10-30 续二十一：★★ 黑屏定性完成 —— cocos 画不出来，Android 原生浮层正常

截屏量化 + 目视结果：
```
非黑像素占比 13.72%，最亮像素 (255,255,255)
画面内容：① QuickSDK 红包营销弹窗（"恭喜您获得一个幸运红包…立即领取"，纯红渐变）
         ② 顶部 toast "139****8901 领取了 6元 的红包" + 关闭按钮 ×
         ③ 左边缘返回箭头
```

**这是决定性的对照实验**：同一帧里
- **Android 原生 View（红包弹窗 / toast）渲染完全正常**（颜色饱满、文字清晰）
- **cocos2d 的整个场景树（scene + layer + 5 个 sprite + 3 个 label）一个像素都没画**

而续二十已证实场景树结构完整、`PM_LayerStart::create()` 返回非 null、逻辑链跑通。
**结论：黑屏 = cocos 的 GL 渲染管线失效，与游戏逻辑无关。**

对应 logcat：
```
cocos2d: ERROR: Failed to link program: 61
OpenGL error 0x0501 (GL_INVALID_VALUE)
```
**因此「Metal 下 Failed to link program: 61 属良性」这条旧结论正式撤回** —— 它就是黑屏原因。

**下一步（方向明确，优先级最高）**：
1. 换 GPU 后端验证：`emulator -avd pkq -gpu swiftshader_indirect`（软件渲染），
   若 cocos 能画出来即证实是 Metal/GLES shader 兼容问题；
2. 若 swiftshader 有效，则长期方案是固定该 GPU 模式并写入 `restart_env.sh`；
3. 若仍黑，则查具体失败的 program（哪个 shader、GLSL 版本/精度/attribute 不匹配）。

**附带发现**：QuickSDK 的红包营销弹窗是 **Android 原生浮层**，会盖住游戏并拦截点击。
它由 `com.quickgamesdk` 的 Java 代码弹出（**改 dex 不可行**，只能从 so 侧阻止触发，
或直接点击其关闭按钮 ×）。进主城后若要自动化操作，需要先处理这个浮层。

### 2026-10-30 续二十二：★★★ 黑屏彻底解决 —— GPU 后端必须用 swiftshader_indirect

**换 GPU 后端后一次成功**：
```
emulator -avd pkq -gpu swiftshader_indirect -no-snapshot-save -no-audio
```
同一 so（fix12）、同一环境下：
| 指标 | 之前（默认 Metal） | 现在（swiftshader） |
|---|---|---|
| `Failed to link program` 次数 | 1+ | **0** |
| `OpenGL error 0x0501` | 有 | 无 |
| 截屏非黑像素 | 13.72%（全是 Android 浮层） | **88.33%** |
| 画面 | cocos 全黑 | **游戏完整渲染** |

**实际画面内容**（截屏确认）：
- 「热血精灵王」标题 logo（紫色龙形）
- 右上角 `版本:9.7.1  Build:9.7.1  Res:2022122216`
- 全屏立绘：烈空坐 + 满月 + 水晶场景（紫/蓝渐变，光影正常）
- 右下角 `12+ CADPA 适龄提示`
- 底部版号/出版信息完整可读
- 顶部仍有 QuickSDK 红包 toast（Android 原生浮层）

**同时 `init successed`、`go to : TK_SceneServerList` = 1**，逻辑链不受影响。

**结论 / 永久配置**：
- **本项目模拟器必须用 `-gpu swiftshader_indirect`**；默认 Metal 后端会因
  `Failed to link program: 61` 导致 cocos 全部绘制失败（场景树正常但零像素）。
- 此前记录的「不要换 GPU 模式」「Failed to link program 属良性」**两条均撤回**。
- 标准启动命令改为：
  ```
  $HOME/android-sdk/emulator/emulator -avd pkq -gpu swiftshader_indirect \
      -no-snapshot-save -no-audio &
  ```
  （`restart_env.sh` 不负责启动模拟器，此命令已写入本文档作为唯一启动方式。）

**下一步**：画面通了，可以开始走真实交互 —— 点红包 toast 的 ×、点登录/开始按钮，
朝 M5（进主城）推进。

### 2026-10-30 续二十三：渲染通了之后的实际状态 —— 登录背景可见，但登录 UI 仍缺

关掉红包 toast（点击 ≈(880,271)）后截屏：**标题背景正常显示**（热血精灵王 logo、
烈空坐立绘、满月、版号文本、右上版本号），说明渲染问题已彻底解决。

场景树 dump（当前稳定态，共 100 个 sprite/label/menu 节点）：
```
0|CCScene
1|TK_SceneLoginBackground
2|CCLayer
3|CCLayerColor  1500x1500  world=(-435,-199)   ← 超大全屏色块（疑似遮罩/背景底色）
3|CCNode  640x1222
5|CCLayer  world=(640,1659)                    ← 位于屏幕之外的 layer（y=1659 > 1223）
3|CCNode 640x1222 / 640x960 ×2
5|CCMenuItemImage  82x106  world=(591,161)     ← 唯一的菜单按钮，右下角
3|CCLayer
```
**观察**：
1. 有 **100 个节点**，UI 资源已加载（不是空场景）。
2. 唯一的 `CCMenuItemImage` 在 `world=(591,161)`，换算到屏幕像素约 `(997,1792)`
   （640x1223 → 1080x2340 比例 1.6875，y 需翻转）。
3. 另有 `CCLayer world=(640,1659)` —— **y 超出场景高度 1223，位于屏幕外**，
   疑似本应上滑出现的登录面板（`TK_LayerFirstLogin`？）被放在了屏幕外。
4. `CCLayerColor 1500x1500 world=(-435,-199)` 是超大全屏色块，可能是遮挡层。

**下一步**：
1. 先点 `world=(591,161)` 那个 `CCMenuItemImage`（屏幕 ≈(997,1792)），看是否触发下一步；
2. 若无效，重点查那个 **y=1659 屏幕外的 CCLayer** —— 很可能登录面板就该在那里，
   只是没有执行上移动画（`CCMoveTo`/`CCEaseBackOut`），把它移进屏幕即可（可用
   frida 直接 `setPosition` 验证，或 patch 对应 action）；
3. 用 `frida` 枚举 `CCMenuItemImage` 的 target/selector，确认它绑的是什么功能。

### 2026-10-30 续二十四：移动屏幕外节点无效 —— 登录 UI 真的不存在于本场景

写 `tools/frida_move_layer.py`（走场景树、找出 y 超界的节点并 `setPositionY(0)`，
`CCNode::setPositionY @0x1f2b4e8`），实测：
```
offscreen y=-423.6 depth=4 -> setPositionY(0)
offscreen y=-401.8 depth=6 ×4
offscreen y=-432.5 depth=5
moved=9
```
截屏非黑仍为 88.33%，画面**没有出现任何登录 UI** —— 被移动的 9 个节点都只是
装饰性元素（负 y 的挂件/特效）。

**修正一个坐标误读**：dump 里 `CCLayer world=(640,1659)` 的 **local 是 (0,0)**，
1659 是**世界坐标**（父节点被移动过）。我的探针按 **local y** 判定超界，所以没匹配到它，
`local=(0,0)` 的层本来就在正确位置。**「登录面板被放在屏幕外」这个假设撤回。**

**当前确定状态**：`TK_SceneLoginBackground` 场景的内容就是「背景美术 + 版本号 +
Android 原生红包浮层」，**没有登录按钮/输入框等任何交互 UI**。即
`TK_LayerFirstLogin` 要么根本没被创建，要么创建后未被 addChild（此前 addChild 探针
抓到的 parent 是中层 layer，但那次 hook 命中的可能是另一处 addChild）。

**下一步建议**：
1. hook `TK_LayerFirstLogin::create`（`0x1d02674`）的 **onLeave 返回值**，确认它返回
   非 null 且被 `addChild` —— 之前只确认了"被调用"，没确认"被挂上"；
2. 若确认已挂上却不可见，查它的 `setVisible`/`opacity`/`scale`；
3. 另一条更快的路：**放弃登录 UI**。我们的目的是进主城，而 SDK 登录链已由
   `build_jni_login` 打通。可直接 hook `TK_SceneServerList::getInstance` 之后，
   用 frida 调用 `PM_LayerCampaign` / 服务器列表场景的 `scene()` 并 `replaceScene`，
   跳过登录界面直接进服务器列表 → 选服 → 主城。

**重要（交互前提）**：QuickSDK 红包浮层会**反复弹出**（每次场景切换都弹），
是 Android 原生 View，会拦截点击。自动化操作前必须先点掉它的 ×（约屏幕 880,271），
或从 so 侧阻止触发。

### 2026-10-30 续二十五：★★★ 路线 2 成功 —— 绕过登录 UI 直接进入「选择服务器」界面

**做法**（`tools/frida_goto_serverlist.py`）：在**渲染线程**里调用
`TK_SceneServerList::create()` 并 `CCDirector::replaceScene`，彻底跳过登录界面。
```
hook ok
create()=0x7d6a01d140
replaceScene done
```
**关键实现要点**：
- `TK_SceneServerList` **没有 `scene()` 方法**，只有 `create() @0x1e58290`，它直接返回
  一个可用的 `CCScene`。
- **不能在 JS 线程直接调用 cocos 的 create/UI 函数** —— 会 hang 到 `script.load()`
  超时（`frida.TransportError: timeout was reached`）。必须在**主/渲染线程**执行：
  hook `CCDirector::drawScene @0x1f36748`，在 `onEnter` 里数帧（跳过前 2 帧）后执行。

**实测画面（截屏确认，非黑 66.59%）**：
```
┌─ 选择服务器 ────────────────── × ┐
│ [搜索服务器      ] [ 搜索 ]        │
│            全部服务器              │
│ ┌ 1区 │ 1 │ 新 ┐                  │
│                                    │
│        （中间是 QuickSDK 红包浮层） │
└────────────────────────────────────┘
```
即 **M5 的关键一步达成**：服务器列表界面完整渲染且可交互（有 1区 服务器条目）。

**下一步**：
1. **点「1区」条目进主城**。坐标换算：条目在 display(230,668) → 原图 ≈(269,781)，
   已尝试点击但**未生效**（可能因为红包浮层拦截触摸，或该行需要点右侧「新」按钮）。
   建议：先用 frida 枚举该 `CCMenuItem` 并直接 `activate()`，绕开触摸坐标问题。
2. **红包浮层必须处理**：它**没有可见的关闭按钮**，只有「立即领取」，且每次场景切换都弹。
   它是 Android 原生 View → 会吞掉所有点击。**这现在是进主城最大的拦路虎。**
   处理方式：从 so 侧阻止其弹出（找触发它的 JNI 调用），或用 frida hook 把它
   `setVisibility(GONE)`（需要 Java hook，但**不改 dex**，frida 运行时 hook 是允许的）。

### 2026-10-30 续二十六：服务器列表场景的节点结构（62 节点）

dump「选择服务器」场景（当前 running scene）关键子树：
```
d=2 i=5  pos=(0,262)
d=3 i=0  pos=(131,719) w=200   ← 疑似服务器行/面板
d=4 i=0  pos=(0,0)  w=0
  d=5  tag=0..8  w=6  pos=四角(0/194, 0/44)   ← 九宫格(scale9)贴图，不是按钮
d=3 i=1  pos=(131,717) w=200   ← 与上一条几乎重合
```
**结论**：那 9 个 tag=0..8、`w=6`、位置在四角（0/194 × 0/44）的节点是**九宫格贴图的
9 个切片**，不是可点按钮。所以"点 1区 条目"的坐标猜测不可靠，列表行本身在
`(131,719)` / `(131,717)` 附近，宽 200。

**下一步（更可靠的判定方式）**：
1. 按 RTTI 精确筛出 `CCMenuItem*` 子类（不要靠 tag/尺寸猜），再对候选调用
   `CCMenuItem::activate`（`0x1f560cc`）；注意 `activate` 内部会处理启用状态与音效。
2. **或者先解决红包浮层**：它是 Android 原生 View，`adb input tap` 完全无效
   （已验证两次），必须用 frida 的 Java hook 拿到那个 View 并 `setVisibility(View.GONE)`，
   或从 so 侧让触发它的 JNI 调用不执行。**在浮层消失前，任何基于触摸的验证都不可信。**

**教训**：`adb shell input tap` 对 cocos 内 UI 有效（红包 toast 的 × 点掉过），
但对**盖在上面的 Android 原生浮层**无效，且浮层会吞掉所有触摸 —— 判断"点击是否生效"
前必须先确认浮层是否还在。

### 2026-10-30 续二十七：Java 桥在本进程上不可用（perform 超时 / performNow 崩溃）

为隐藏 QuickSDK 红包浮层，尝试 frida 的 Java 桥枚举 root views：
```
Java.perform(...)     -> script.load() 抛 frida.TransportError: timeout （等主线程被 cocos 渲染循环卡住）
Java.performNow(...)  -> script.load() 抛 frida.TransportError: the connection is closed
                         之后 app 进程消失（pidof 为空），logcat 无 FATAL/SIGSEGV
```
**结论：本 app 的 Java 桥不可靠** —— `perform` 会卡死，`performNow` 直接弄死进程。
**不要再用 `Java.perform*` 去操作这个进程。**

**替代方案（纯 native，已验证安全）**：
1. 红包浮层是 Android View，但它的**显示/隐藏最终由 Java 侧决定**，而 Java 桥不可用 →
   改为**从 so 侧阻断触发它的 JNI 调用**：在 `libgame.so` 里找调用
   `com.quickgamesdk` 相关方法的 JNI 桩（`Java_...` 或 `JNIEnv->CallVoidMethod`），
   patch 成直接 return。这条路与我们已成功的 `build_jni_login` 同一套路。
2. 短期绕行：浮层只挡中间区域（约 display x 300-620 / y 350-670）。
   **「1区」服务器条目在 display (40-440, 640-700)，左下角，未被浮层覆盖** ——
   可以只在该区域点击。此前点击无效更可能是**坐标换算错**，而不是被拦截。
3. 用 native 方式直接激活菜单项：按 RTTI 精确匹配 `CCMenuItem`，调
   `CCMenuItem::activate`（`0x1f560cc`），完全绕开触摸。

**注意**：app 已被 `performNow` 弄死，下次实验前需重新启动。

### 2026-10-30 续二十八：RTTI 识别成功 —— 服务器列表场景只有 2 个 CCMenuItemImage

**正确取类名的方法**（之前写错，导致 `scene=?`）：
```js
var vt = obj.readPointer();               // vtable
var ti = vt.sub(8).readPointer();         // type_info
var np = ti.add(8).readPointer();         // ← 必须二次解引用
return np.readUtf8String();               // 'N7cocos2d7CCSceneE'
```

**服务器列表场景实测**（`tools/frida_list_menu_items.py`）：
```
scene=N7cocos2d7CCSceneE menuItems=2
  N7cocos2d15CCMenuItemImageE@0,0     ptr=0x7d59fbc250
  N7cocos2d15CCMenuItemImageE@320,480 ptr=0x7d59fc2ed0
```
即整个场景**只有 2 个可点菜单项**，其中 `@320,480` 位于画面中心，最可能是
「1区」服务器条目或「进入游戏」按钮。

**踩到的坑（与 create() 同一类）**：直接在 JS 线程调
`CCMenuItem::activate(0x1f560cc)` → `script.load()` 抛 `TransportError: timeout`。
**cocos 的任何 UI 调用都必须放在渲染线程**（hook `CCDirector::drawScene @0x1f36748`
的 onEnter 里执行），这条规律现在已在 `create()`、`activate()` 上各验证一次。

**下一步**：把 `activate(0x7d59fc2ed0)` 放进 drawScene 的 onEnter 里执行，
然后截屏 + 看 logcat 是否出现新的 `go to :` 场景名。

### 2026-10-30 续二十九：服务器列表可稳定进入，但「1区」行不是 CCMenuItem

一条脚本内完成两步（先装场景、等 60 帧再枚举激活）：
```
armed
scene installed=0x7d6a0b84e0
now scene=18TK_SceneServerList      ← 成功进入服务器列表
menuItems=1 0x7d59fc0310@0,3        ← 只有 1 个，位于原点 = 面板关闭按钮
activate ok 0x7d59fc0310
```
激活后 logcat 无新 `go to :`，画面仍是服务器列表（截屏确认：选择服务器 /
搜索服务器 / 全部服务器 / **1区 | 1 | 新** 全部正常渲染）。

**结论**：「1区」那一行**不是 `CCMenuItem`**，而是自定义控件（或带触摸监听的
CCLayer/CCScrollView），所以 `CCMenuItem::activate` 对它无效。

**另一条好消息**：场景可稳定进入（`18TK_SceneServerList`，注意类名带长度前缀 18），
且进场景后 UI 需要约 60 帧才建好 —— 早于 60 帧枚举会得到 `no target`。

**下一步（两条）**：
1. **触摸点击**：行在 display(40-440, 640-700) → 原图 x≈47-515、y≈749-819，
   中心约 **(280, 784)**。此前点 (269,781) 无效，可能是浮层遮挡（浮层 display x 300+
   与原图 x 351+ 与其重叠）→ **先点浮层的关闭区或移到 x<330 再点**。
2. **找触摸处理入口**：hook `CCLayer`/`CCScrollView` 的触摸回调
   （`ccTouchBegan`/`onTouchBegan`），或用 frida 枚举该行的子节点找到真正的
   `CCControlButton`。

### 2026-10-30 续三十：★ 触摸确实全被 Android 浮层吃掉（结论恢复并有了证据链）

三次点击实验，结果截然不同：
| 点击目标 | 坐标 | 结果 |
|---|---|---|
| 红包 **toast** 的 ×（Android 原生） | (880,271) | **立即生效**（toast 消失） |
| 服务器行「1区」（cocos UI） | (269,781) | 无任何反应 |
| 服务器行左侧避开浮层处（cocos UI） | (200,784) | 无任何反应 |
| 面板右上 ×（cocos UI） | (1016,390) | 无任何反应，场景未变 |

**结论（此前"浮层只挡中间"的推测撤回）**：触摸事件**全部被 Android 层的 View 消费**，
cocos 一个都没收到。只要那个浮层在，任何基于 `adb shell input tap` 的 cocos 交互都不可能成功。

**因此进主城的前置条件变成：必须先移除 Android 浮层。** 三条候选：
1. **native 侧阻断**：找触发浮层的 JNI 调用并 patch（与 `build_jni_login` 同一套路，
   已验证可行）。查 `libgame.so` 里 `Java_*` 导出符号与 `CallVoidMethod` 调用点。
2. **让浮层不可见**：Java 桥不可用，但可以在 native 层找到浮层对应的
   `android.view.View` 对象并调用 `setVisibility(8)` —— 需要 `JNIEnv` 的
   `GetObjectClass`/`GetMethodID`/`CallVoidMethod`，native 里可做。
3. **用 frida 注入 native 触摸**：绕过 Android 层，直接调 cocos 的触摸入口
   （`CCLayer::ccTouchBegan` 等），或找到服务器行控件的回调函数直接调用。
   **这条路不依赖浮层，最稳。**

**建议下一步走 3**：用 RTTI 找到真正的控件类型（不是 CCMenuItem），
再找它的触摸/点击回调地址直接调用；或用 `CCDirector::sharedDirector()
->getTouchDispatcher()` 手动派发一次 touch。

**当前状态**：场景稳定停在 `18TK_SceneServerList`，UI 完整渲染，只有 1 个
`CCMenuItemImage@(0,3)`（无效）。服务器行是自定义控件。

### 2026-10-30 续三十一：服务器列表的控件构成（决定注入方式）

`18TK_SceneServerList` 的 57 个节点按类型统计：
```
37  CCNode/CCSprite
 8  extension::CCScale9Sprite
 3  CCLabelTTF
 2  CCLayer
 1  extension::CCEditBox        ← 搜索输入框
 1  extension::CCControlButton  ← 唯一的高层按钮
 1  extension::CCTableView      ← 服务器行是表格 cell
 1  CCMenuItemImage             ← 已验证无效(0,3)
```
**关键结论**：「1区」服务器行是 **`CCTableView` 的一个 cell**，不是按钮。
进入游戏需要触发 `CCTableView` 的 cell 点击回调（delegate 的 `tableCellTouched`），
或对 cell 派发触摸。

**符号情况**：
- `CCTableViewDelegate::tableCellTouched` **未导出**（`objdump -T` 里查不到基类实现）
- `CCControl::sendActionsForControlEvents`、`CCControl::ccTouchEnded` 基类实现**未导出**
- `CCControlButton::ccTouchMoved @0x1ed07a0`、`D2Ev @0x1ecfbf4` 有导出

**因此可行的注入方式（按难度）**：
1. **vtable 派发**：从 `CCControlButton`/cell 实例读 vtable，找到 `ccTouchBegan`/`ccTouchEnded`
   槽位直接调用（需先确定槽位索引，可从 `CCControlSwitch::ccTouchEnded @0x1edb154`
   等已导出符号交叉比对）。
2. **手动派发触摸**：`CCDirector::getTouchDispatcher()` → `dispatchTouchEvent`，
   构造一个 `CCTouch` 对象投到 cell 的坐标。需要 `CCTouch` 构造/`setTouchInfo` 地址。
3. **最省事**：先解决 Android 浮层（native 层 `setVisibility(8)`），
   让 `adb input tap` 恢复正常 —— 这条如果成功，后面所有 UI 交互都不用再折腾注入。

**建议**：优先做 3（一次投入，长期受益），失败再回落到 2。

### 2026-10-30 续三十二：★ 窗口层级 —— 浮层是 PopupWindow(SubPanel)，且 BACK 能被游戏收到

`dumpsys window windows` 里本 app 有 4 个窗口：
```
#7  net.crimoon.pm.quickgame/com.crimoon.common.ProjectTK
#8  net.crimoon.pm.quickgame/com.crimoon.common.ProjectTK
#9  SubPanel:net.crimoon.pm.quickgame/com.crimoon.common.ProjectTK   ← 红包浮层
#11 net.crimoon.pm.quickgame/com.crimoon.common.ProjectTK
```
即红包浮层是 **`PopupWindow`（窗口类型 SubPanel）**，独立于游戏主窗口。

**BACK 键实验（重要）**：`adb shell input keyevent KEYCODE_BACK`
→ 游戏弹出**「提示 / 确认退出游戏吗？ / 确认 取消」**的 **Android 原生对话框**。

**这证明**：
1. **按键事件能到达游戏**（`KEYCODE_BACK` 生效），说明 Activity 有焦点；
2. 但**触摸事件被 SubPanel 消费**，cocos 收不到；
3. 游戏的退出确认框也是 **Android 原生 UI**（不是 cocos），说明该游戏的 Java 层
   承担了相当一部分 UI —— 这也是为什么红包浮层能盖住 cocos 并吃掉触摸。

**结论与下一步**：PopupWindow 通常响应 BACK 关闭，但这里 BACK 先被游戏消费成了
"退出确认"。可行方向：
1. 先点「取消」回到游戏，再尝试**点击 SubPanel 自己区域外**是否会让它消失
   （PopupWindow 常设 `setOutsideTouchable(true)`）；
2. 或从 native 侧找 `PopupWindow.showAtLocation` 对应的 JNI 调用并 patch 掉；
3. 或利用"按键可达"这一点：很多 cocos 界面支持方向键/回车操作，可尝试
   `KEYCODE_DPAD_DOWN` + `KEYCODE_ENTER` 来选中服务器并确认 —— **这是当前
   最便宜、最可能立即生效的一条**。

### 2026-10-30 续三十三：D-pad 与 HOME 两个绕行方案都失败

| 尝试 | 结果 |
|---|---|
| `DPAD_DOWN ×2` + `DPAD_CENTER` | 无变化（场景仍 `TK_SceneServerList`，截图 69.13%） |
| `KEYCODE_HOME` → 重新 `am start ProjectTK` | SubPanel 数量反而从 3 变 5，画面 66.41%，浮层仍在 |

**结论**：
- cocos 的 `CCTableView`/`CCControlButton` **不响应 D-pad 导航**（按键虽能到达
  应用，但游戏没实现焦点系统）。
- `HOME` 进出**不会**销毁 `PopupWindow`，反而会再弹更多（每次回前台都弹一次）。

**因此按键通道不可行**，只剩两条：
1. **native 侧阻止 PopupWindow**：找 `libgame.so` 里触发它的 JNI 调用并 patch
   （与 `build_jni_login` 同套路，已验证可行）。这是唯一确定性的路。
2. **native 侧注入 cocos 触摸**：构造 `CCTouch` + `touchDispatcher->dispatchTouchEvent`，
   或定位 `CCTableView` delegate 的 `tableCellTouched` 槽位直接调用。

**下一步唯一建议**：走 1。定位方法：在 libgame.so 里找 `Java_` 导出符号或
`GetMethodID`/`CallVoidMethod` 的调用点，搜索字符串如 `show` / `popup` / `红包` /
`quickgame`；命中后再决定 patch 哪一处 `bl`。

### 2026-10-30 续三十四：Java 桥最终结论 —— 延迟执行也不行，且会导致进程重启

用 `setImmediate` 包裹后，`script.load()` 终于能立即返回（解决超时），但：
```
pid 5867
loaded
  java.available=true          ← 桥本身是可用的
（无 'hooked PopupWindow.showAtLocation'）
app=6647                       ← 进程换号了 = 被弄死重启
```
即 `Java.perform`（延迟）**静默挂起**，`Java.performNow`（延迟）**杀死进程**。

**最终结论：本 app 上不能用 frida 的 Java 桥做任何事。** 三次不同写法
（`perform` 直接调 / `performNow` 直接调 / `setImmediate` 延迟调）全部失败。
**不要再尝试。**

**剩下的唯一路径：native 侧注入 cocos 触摸。**
具体方案：
1. `CCDirector::sharedDirector()` → 取 touch dispatcher
2. 构造/复用 `CCTouch`，`setTouchInfo(id, x, y)`
3. `dispatchTouchEvent` 派发到 `CCTableView` 的 cell
4. 或直接定位 `CCTableView` 的 delegate 对象，读 vtable 找 `tableCellTouched` 槽位调用

**辅助信息**：
- `CCControlButton::ccTouchMoved @0x1ed07a0`（可据此反推 `CCControl` 家族 vtable 槽位）
- `CCControlSwitch::ccTouchEnded @0x1edb154`
- 场景 `18TK_SceneServerList` 内有 1 个 `CCTableView`、1 个 `CCControlButton`、
  1 个 `CCEditBox`

### 2026-10-30 续三十五：`libgame.so` 没有弹浮层的 JNI 桩 → 浮层是纯 Java 侧行为

`libgame.so` 的全部 `Java_` 导出（24 个，无 popup 相关）：
```
Cocos2dxRenderer_nativeInit
CommonSdkManager_{login,payFail,payCancel,rescheckovergoLogin,downFiles,
                   toGameStartNative,toSendGift,toGameLogout,onGuestToNormal}
WeiboManager_{loginSucess,loginFail,onLogOutSuccess,shareSucess,shareFail,
              shareFailRepeate,enterBackGround,enterFront,
              sinaAppKey,sinaAppSeceret,sinaURL,sinaName,tcAppKey,tcAppSeceret}
```
**没有任何"显示浮层/弹窗"的桩** → 红包 PopupWindow 是 **QuickSDK 的 Java 代码自己弹的**
（在登录成功 / onResume 时），不是 native 触发。

**因此**：
- ❌ 不能靠 patch JNI 桩来阻止它（没有桩可 patch）
- ❌ 不能改 dex（签名校验，重签必死）
- ✅ **只剩 native 注入 cocos 触摸一条路**

**注入实现要点**（下一轮直接照做）：
1. frida 里拿到 `CCTableView` 实例（RTTI 匹配 `CCTableView`），以及场景内
   `CCControlButton`。
2. 读实例 vtable，用已导出符号标定槽位：
   - `CCControlButton::ccTouchMoved @0x1ed07a0`
   - `CCControlSwitch::ccTouchEnded @0x1edb154` / `ccTouchBegan @0x1ed4a2c`(thunk)
   槽位顺序在 cocos2d-x 3.x 里是 `ccTouchBegan/ccTouchMoved/ccTouchEnded/ccTouchCancelled`
   连续四个，据此推出 `ccTouchEnded` 地址。
3. `CCTouch` 无法方便构造 → **改走 delegate 路线**：
   读 `CCTableView` 的 delegate 指针（`CCScrollView::getDelegate()` 或私有偏移），
   再按 delegate 的 vtable 找 `tableCellTouched(CCTableView*, CCTableViewCell*)`，
   直接以 (table, cell) 调用。
4. cell 从 `CCTableView::cellAtIndex(0)`（或遍历 `getChildren` 里 tag 为 cell 的节点）拿。

### 2026-10-30 续三十六：新增 delegate 定位工具；本轮未取到数据（app 状态不对）

新增 `tools/frida_find_table_delegate.py`：在场景图里按 RTTI 找 `CCTableView`，
然后扫描对象头 0x120 字节里所有「指向模块内且有合法 RTTI」的成员指针，
打印 `+偏移 = 指针 类名` —— 用来认出 delegate / dataSource 等成员。

**本轮失败原因是 app 状态不对**，不是脚本问题：
```
frida_dump_scene.py →
  0|tag=-1|...|N7cocos2d7CCSceneE          ← 运行的是裸 CCScene
  1|tag=-1|...|23TK_SceneLoginBackground   ← 里面是登录背景
```
即当前停在**登录背景**，不在 `TK_SceneServerList`（logcat 里的
`go to : TK_SceneServerList` 是上一轮的残留，不是本轮）。同时
`frida_goto_serverlist.py` 本轮只打印了 `hook ok`，**没有**打印
`create()=… / replaceScene done`，说明渲染线程的 replaceScene 没执行到。

**下一轮的正确顺序**（必须严格按此，否则状态会错）：
1. `adb shell am force-stop net.crimoon.pm.quickgame`
2. `am start -n net.crimoon.pm.quickgame/com.crimoon.common.SplashActivity`
3. 等 ~80s，确认 `adb logcat -c` 后新日志里出现 `go to : TK_SceneServerList`
4. **立刻**跑 `tools/frida_find_table_delegate.py`（此时场景就在列表页，
   不需要再 replaceScene）
5. 拿到 delegate 的 `+offset` 与类名后，读它的 vtable 找
   `tableCellTouched(CCTableView*, CCTableViewCell*)` 槽位并调用

**教训**：`frida_goto_serverlist.py` 依赖"客户端已自然走到列表页"这个前提吗？
不是——它可以自己 replaceScene，但它 hook 的是 `drawScene`，若 attach 时
场景正处在 CheckOver 重建过程中，帧计数器可能已经错过。**更稳的做法是
让客户端自然走到列表页，只在需要时用 frida 读，不用 frida 改场景。**

### 2026-10-30 续三十七：环境退化 —— 客户端 `init failed`，需先修环境再谈进服

按续三十六的顺序强制重启客户端后：
```
goto=0                              ← 没走到服务器列表
frida: access violation @0xb8       ← director 还没有 running scene
logcat: "init failed"               ← SDK 初始化失败
emulator=up  server=up  dns=up      ← 进程都在，但客户端 init 仍失败
```
即**不是脚本问题，是环境问题**：三个后端进程都活着，但客户端 `init failed`。
已知这类失败的根因是 **netd DNS**（负缓存 / `ctl.restart netd` 丢 resolver），
以及 gateway 侧的 `/<productCode>[-]<channelType>.html` 响应。

**下一轮第一步必须是修环境，而不是继续做 delegate 定位：**
1. `adb root` → `bash tools/restart_env.sh`（会重推 so、修 DNS、重起 frida-server）
2. `adb shell "nohup /data/local/tmp/frida-server >/dev/null 2>&1 &"`
3. `adb logcat -c` → `am force-stop` → `am start SplashActivity`
4. 等 80~100s，确认 `init successed` **且** `go to : TK_SceneServerList`
5. 立刻跑 `tools/frida_find_table_delegate.py`

**重要**：`restart_env.sh` 默认推 `build/libgame_fix12.so`（md5
`2b7a1694b632ad42729773a8d522051a`），这是 3/3 稳定基线，不要换成 fix14。

### 2026-10-30 续三十八：★ 找到了 CCTableView 和 delegate 子对象

环境修复后（`restart_env.sh`，so=fix12）→ `init successed` +
`go to : TK_SceneServerList`，但**自然流程只打日志不真进场景**（dump 出的仍是
裸 CCScene，112 节点、无 TK_ 类名）。用 `frida_goto_serverlist.py` 强制装场景后成功：
```
hook ok
create()=0x7d6a0c2db0
replaceScene done
table=0x7d8a0a3480 class=N7cocos2d9extension11CCTableViewE
```

**关键坑（已修）**：扫成员指针时不能判 `inModule(v)` —— 对象在**堆**上，
只有它的 **vtable** 在模块里。改成 `inModule(v.readPointer())` 后立刻有数据，
扫描范围也从 0x120 扩到 0x400。

**CCTableView 成员布局（实测）**：
```
+c0  CCNode                  
+f8  CCScheduler
+100 CCActionManager
+198 CCTableView      0x7d8a0a3760   ← 另一个关联 table view
+1b0 CCLayer          0x7d59fc4750
+1e8 CCArray
+218 self             0x7d8a0a3480
+288 self             0x7d8a0a3480
+318 CCArrayForObjectSorting
+320 CCArrayForObjectSorting
+328 18TK_SceneServerList  0x7d6a0c2f78   ← ★ delegate
+330 18TK_SceneServerList  0x7d6a0c2f80   ← ★ dataSource
```

**结论**：`CCTableView` 的 **delegate 就是 `TK_SceneServerList` 自身**
（多继承子对象，`scene + 0x1c8`，因为 scene=0x7d6a0c2db0）。
`+328`/`+330` 两个指针相差 8 字节，正是多继承下 `CCTableViewDelegate` 与
`CCTableViewDataSource` 两个基类子对象的位置。

**下一轮**：读 `0x7d6a0c2f78` 的 vtable，找
`tableCellTouched(CCTableView*, CCTableViewCell*)` 槽位 → 取 cell 0 → 调用。
（注意指针每次运行都变，必须每次重新定位，不能硬编码。）

### 2026-10-30 续三十九：★★ 服务器行的点击回调是空实现（`tableCellTouched` 只有 `ret`）

**决定性证据**
```
_ZN18TK_SceneServerList16tableCellTouchedE @0x1e57c78:
  1e57c78: d65f03c0      ret            ← 4 字节，空函数
```
即 `CCTableView::ccTouchEnded` 派发到 delegate 的 `tableCellTouched` 时，
**`TK_SceneServerList` 什么也不做**。

**唯一的 CCMenuItem 选择器也不是服务器行**
```
onResolveCCBCCMenuItemSelector @0x1e57cec
  strcmp(name, "onCloseClick")        ← 选择器名 0x236f550 = "onCloseClick"
  → SEL = *(0x2c2d990) = *ABS*+0x1e57c94 = onBackClicked
```
整个场景只有 **一个** CCB 菜单选择器 `onCloseClick`，映射到 `onBackClicked`（关闭面板）。
也就是说：**服务器列表里没有任何"点击进入服务器"的菜单项回调。**

**这解释了为什么所有点击尝试都失败** —— 不只是浮层挡触摸，
**即使触摸能到达 cocos，「1区」那一行本身也没有绑定任何进入逻辑**。

**策略必须调整**。三条新方向：
1. **`TK_ServerList` 单例**（`TK_ServerList::getInstance @0x1e5de88`）—— 服务器行点击后本该
   调它设置当前服务器并发协议。查它的方法（`setServerID` / `getCurrentServer` /
   `onSelectServer` 之类），**直接调用**，绕开 UI。
2. **找 `cs_enter_server` / `cs_select_server` 之类的协议发送点**：全局搜字符串
   `enter_server` / `select_server` / `cs_` 前缀，定位发送函数后直接调用。
3. **`TK_ServerList` 里存着服务器条目数据**（刚才 `+328` 的 delegate 是 scene，
   但 `+198` 还有另一个 CCTableView 0x7d8a0a3760），可能真正可点的是那个。

**下一步首选方向 2**：协议层是最终目标，绕开 UI 直接发协议最可靠。

### 2026-10-30 续四十：★★★ 打通「直接调 cs_* 发送函数」的能力（绕开全部 UI）

从服务端 handler 名反推出客户端类名，是这次的关键技巧：
```
server: Handle_PM_ClassicServerManager__cs_account_classic_server_switch
        ↓ 类名直接来自 handler 名
lib:    _ZN23PM_ClassicServerManager11getInstanceEv          @0x1216d3c
        _ZN23PM_ClassicServerManager32cs_account_classic_server_switchEv @0x1216f40
```
frida 调用结果：
```
instance=0x7cba173490
switch sent
```
**服务端日志确认收到**（`grep -c classic_server /tmp/pkq_srv.log` = 1）。

**即：以后任何客户端协议都可以这样发**——
1. 在 `src/generated_handlers.cpp` 里找 `Handle_<类名>__<cs_命令名>` 拿到类名
2. `objdump -T build/libgame_fix12.so | grep <类名>` 拿到 `getInstance` 和 `cs_*` 地址
3. frida 里 `getInstance()` → `cs_xxx(instance, ...)` 直接发送

**注意**：发送函数不碰 cocos，**可以直接在 JS 线程调用**（不像 create/activate
必须进渲染线程）—— 这是一条重要的区别。

**但 `cs_account_classic_server_switch` 不是"进入世界"**：场景没变
（仍是 `go to : TK_SceneServerList`），且客户端**没有** `sc_..._switch` 回复处理器
→ 它只是"切换经典服"的设置命令。

**下一步**：用同一套方法找真正的"进入游戏世界"协议。候选：
- `cs_account_classic_server`（@0x1216dc8，拉服务器列表）
- 查 `generated_handlers.cpp` 里 `Handle_*` 名含 `enter`/`game`/`world` 的
- 也可以在 `PM_CommonDataManager` 里找角色进入相关的 `cs_*`

**这一步的真正价值**：UI 完全不再是瓶颈。只要知道协议名，就能发出去看服务端反应。

### 2026-10-30 续四十一：★★★ 找到进入世界的真正分支，但 `TK_SceneLoading` 需要额外握手

**反汇编 `sc_account_login` 的 flag2==1 分支（`0x1d07cdc`）**：
```
1d07cdc: mov  w0, #0x0
1d07ce0: bl   TK_SceneLoading::create(bool)   @0x1e48ff8   ← 进入世界的入口
1d07ce4: mov  x1, x0
1d07cec: ldr  x2, [x20, #0x158]               ← addChild (vtable 偏移)
1d07cf4: blr  x2
1d07cf8: strb wzr, [x20, #0x1d1]              ← 清一个标志位
```
对比 flag2==0 分支（`0x1d07a58`）：只发 `cs_role_info`，**不进 isLoading** ——
这就是之前一直停在服务器列表的原因。

**实测 flag2=1（服务端 `src/world.cpp` 改 `WriteU8(1)`）**：
```
logcat:   init successed        （唯一一条，没有任何 go to :）
服务端:    0 个 cs_ 请求
截屏:      non-black 0.0%（全黑）
```
→ `TK_SceneLoading` 场景建起来了，但**全黑且不发任何请求**，说明它需要一次
资源/数据握手（加载进度、`cs_*` 拉取）我们没有提供。

**已回滚**：`src/world.cpp` 恢复 `WriteU8(0)`，并写明原因。

**下一步（明确）**：
1. 反汇编 `TK_SceneLoading::create @0x1e48ff8` 看 `bool` 参数的含义（false 可能是
   "不播放动画/直接完成"）。
2. 找 `TK_SceneLoading` 的 `init` / `onEnter` / `update`：它多半在等一个进度回调，
   或在等某个 `sc_*` 数据到位。
3. 看 `PM_LayerStart::scene()` 与 `TK_SceneLoading` 的关系 —— 也许正确顺序是
   `TK_SceneLoading` → 加载完 → `PM_LayerStart::scene()`（主城），而我们缺了后者。
4. 一旦 loading 能过，主城（M5）即达成，随后是 M6 战斗/M7 持久化。

### 2026-10-30 续四十二：★ `TK_SceneLoading` 内部结构 —— `toEngerGame` 才是真入口

`TK_SceneLoading` 的成员（全部已导出）：
```
create(bool)              @0x1e48ff8   ← flag2==1 分支调用它（传 false）
init(bool)                @0x1e4a2ac   ← bool 存在 w22，先 CCLayer::init 再建
                                          createDisableTouchLayer，然后加子节点
cs_account_login()        @0x1e49d98   ← ★ loading 场景自己发 cs_account_login
onServerMsgRecv()         @0x1e4abdc   ← 收应答
toEngerGame()             @0x1e49d58   ← ★★ 真正的"进入游戏"（0x40 字节）
initDataOnFrame()         @0x1e4914c   ← 逐帧初始化数据（0x914 字节，很长）
goUpdate(CCObject*)       @0x1e487bc
clearData()               @0x1e489f0
initConnect()             @0x1e4a2a8   ← 只有 4 字节 = ret，空实现
```

**推断的完整链路**：
```
flag2==1 → TK_SceneLoading::create(false) → init(false)
        → cs_account_login()            ← 重新登录（这次带服务器上下文）
        → onServerMsgRecv()             ← 收 sc_account_login
        → initDataOnFrame()（多帧加载数据）
        → toEngerGame()                 ← 切换到主城
```

**为什么 flag2=1 实测全黑 + 0 请求**：`cs_account_login()` 没被触发，说明
`init(false)` 之后有一步没走通。`initConnect` 是空 `ret`，可能正常；
更可能是 `create(false)` 的 `false` 表示"不自动启动"，需要外部驱动。

**下一轮三个候选（按成本排序）**：
1. **直接调 `toEngerGame()`**：先让客户端自然走到任意有 scene 的状态，
   用 frida 找到 `TK_SceneLoading` 实例（若存在），或在渲染线程里
   `create(false)` 后手动调 `cs_account_login()` / `toEngerGame()`。
2. **看 `onServerMsgRecv`**（0x990 字节）：它处理 `sc_account_login` 的应答，
   里面应该有"数据齐了 → toEngerGame()"的判断条件，从而反推出服务端该发什么。
3. **`initDataOnFrame`**（0x914 字节）：逐帧加载，可能读本地配置或等资源。

**建议先做 2**：它直接告诉我们服务端需要提供什么，不用猜。

### 2026-10-30 续四十三：★★★ 主城入口就是 `TK_SceneMain::scene(true)` —— 可以自己跳进去

**`TK_SceneLoading::toEngerGame @0x1e49d58` 全文就是 4 步**：
```
1e49d60: bl  CCDirector::sharedDirector          @0x1f35100
1e49d68: mov w0, #0x1
1e49d6c: bl  TK_SceneMain::scene(bool)           @0x1e5039c   ← ★ 主城场景
1e49d78: bl  CCDirector::replaceScene            @0x1f35c9c
1e49d7c: bl  TK_SDKManager::getInstance          @0x1165820
1e49d84: ldr x1, [x1, #0x108]  →  blr x1        ← SDK 回调，可省
```
即 `toEngerGame()` 等价于：
```c
CCDirector::sharedDirector()->replaceScene(TK_SceneMain::scene(1));
TK_SDKManager::getInstance()->vtable[0x108/8]();
```

**这就把 M5 变成和进服务器列表完全一样的操作**：
在渲染线程（hook `CCDirector::drawScene @0x1f36748`）里调
`TK_SceneMain::scene(1)` + `replaceScene` 即可直接进主城，不需要
`TK_SceneLoading` 那一整套握手。

**已加入工具** `tools/frida_goto_maincity.py`（与 `frida_goto_serverlist.py` 同构）。

**本轮未能验证**：两次尝试都因环境退化失败——
第一次客户端还停在 flag2=1 的黑屏态（drawScene 没跑，hook 未触发），
第二次重启后 `init failed`（netd DNS 老问题）。
**必须先 `bash tools/restart_env.sh` 再试。**

**下一轮顺序（严格）**：
1. `adb root` → `bash tools/restart_env.sh`
2. `adb shell "nohup /data/local/tmp/frida-server >/dev/null 2>&1 &"`
3. `logcat -c` → `am force-stop` → `am start SplashActivity`
4. 等 95s，确认 `init successed`（**不要**要求 `go to :`，只要能渲染即可）
5. `~/pkq-venv/bin/python -u tools/frida_goto_maincity.py`
6. 截屏 + 服务端日志看主城是否发 `cs_*` 请求

**若成功**：M5 达成（进入游戏世界），随后立刻做 M6（战斗/挂机）。

### 2026-10-30 续四十四：`TK_SceneMain::scene(1)` 直接调用崩溃 —— 主城需要先有数据

环境恢复后（`so ok / frida 1 / init successed / go to : TK_SceneServerList`），
运行 `tools/frida_goto_maincity.py`：
```
armed
ERR Error: access violation accessing 0x38      ← mainScene(1) 内部解引用了空指针
non-black 88.33%（画面仍是登录背景）
```

**结论**：`TK_SceneMain::scene(true)` 不能空手调用 —— 它在构造主城时会解引用
某个**必须由 `TK_SceneLoading` 的加载流程填充**的单例/数据（访问 0x38 说明是
对象偏移，不是野指针）。

**因此链路顺序是不可颠倒的**：
```
TK_SceneLoading::create(false) → init(false) → cs_account_login()
  → sc_account_login 应答 → onServerMsgRecv() → initDataOnFrame()
  → toEngerGame() → TK_SceneMain::scene(1)      ← 此时数据已就位，才不会崩
```
**不能再试图跳过 loading 直接建主城。**

**下一轮必须回到 `TK_SceneLoading` 的握手**，具体做法：
1. 在渲染线程调用 `TK_SceneLoading::create(false)` 并 `replaceScene`（同服务器列表套路），
   观察它是否自动发 `cs_account_login`（`TK_SceneLoading::cs_account_login @0x1e49d98`）。
2. 若不发，就在同一渲染线程里手动调 `cs_account_login()`；
   注意它可能和 `TK_LayerFirstLogin::cs_account_login` 不同（后者无参）。
3. 服务端按 `sc_account_login` 正常应答后，看 `onServerMsgRecv` 是否推进到
   `initDataOnFrame` 及后续 `cs_*` 请求（服务端日志会显示）。
4. 依次补齐服务端应答，直到 `toEngerGame` 自然触发。

**关键**：这条路的每一步都有 logcat / 服务端日志可观测，比猜 UI 可靠得多。

### 2026-10-30 续四十五：★★★ 装上 TK_SceneLoading 后触发 179 个 cs_ 请求 —— 加载握手真的跑起来了

在渲染线程执行 `TK_SceneLoading::create(0)` + `replaceScene`：
```
loading=0x7d59fba9d0
installed
服务端：cs_ 计数 before=0 → after=179    ← ★ 爆发式拉取
        117 个不同命令（cs_task_get_info / cs_combine_info / cs_team_new_status / ...）
        0 个 unhandled / unknown cmd
场景：  scene=0x7d59fba9d0  15TK_SceneLoading
        子节点 14TK_MessageBox3        ← ★ 卡在消息框
截屏：  non-black 3.2%（基本全黑）
logcat：无新 go to :
```

**结论**：
1. **`TK_SceneLoading` 是正确入口**，它会自动发起整套主城数据请求（179 条），
   说明服务端只要能正确应答，加载就能推进。
2. 服务端**没有报任何 unhandled cmd**，117 个命令都有 handler。
3. 但客户端**弹了 `TK_MessageBox3`** 且不再推进 → 某个应答的内容不满足客户端期望
   （很可能某个 `sc_*` 字段缺失/为 0 导致校验失败），于是弹框阻断。

**下一轮（明确）**：
1. **看 `TK_MessageBox3` 的文本**：hook `TK_MessageBox3::create`（或它的 setText /
   `CCLabelTTF::setString`），把消息内容打出来 —— 这是最快确定"哪个应答不对"的方法。
   `strings -a libgame.so | grep -i message` 找相关符号。
2. 也可从 `initDataOnFrame @0x1e4914c`（0x914 字节）反推它在等哪个数据、超时后弹框。
3. 拿到文本后，回到服务端对应 handler 补齐字段。

**这是 M5 的决定性进展**：从"不知道要发什么"变成"数据已经在流动，只差某一项不满足"。

### 2026-10-30 续四十六：`TK_MessageBox3` 的构造调用点（下轮从这里读文本）

`TK_MessageBox3` 可用符号：
```
ctor  C1Ev @0x1d92488       init    @0x1d94334
ccTouchBegan @0x1d90648     MessageOver @0x1d901ac
onResolveCCBCCControlSelector @0x1d8f3d8
```
（**没有** 导出 `create`/`setText`，所以不能直接 hook 文本）

**全部 3 个构造调用点**（`objdump -d | grep -B1 "bl 0x1d92488"`）：
```
0x113aa08   （在 0x113a9e0 NSGameHelper::createDisableTouchLayer 附近）
0x137c01c
0x148d4f0
```
`TK_SceneLoading::init @0x1e4a2ec` 正好调 `NSGameHelper::createDisableTouchLayer`，
说明 `0x113aa08` 很可能是"通用错误提示"的封装，和我们看到的框有关。

**下一轮顺序**：
1. 反汇编 `0x113a9e0` 附近的函数（含 `0x113aa08`），看它取消息文本的来源
   —— 通常是 `__cxa` 之外的一个字符串常量 `adrp+add`，读出来就知道提示内容。
2. 同样看 `0x137c000` / `0x148d4e0` 两个调用点所在函数。
3. 定位到具体文本后，回到服务端找对应 handler 的应答字段。

**备选（更省事）**：hook `CCLabelTTF::setString`（或 `initWithString`），在
`TK_SceneLoading` 场景里过滤出不含中文数字/常规 UI 的短字符串，直接打印弹框文本。
需要 `objdump -T | grep CCLabelTTF` 拿地址。

**当前可复现状态**：`tools/frida_goto_serverlist.py` 装列表 → 但不必要；
直接
```
渲染线程: TK_SceneLoading::create(0) @0x1e48ff8 + replaceScene @0x1f35c9c
```
即可复现「179 请求 + MessageBox3 卡住」。

### 2026-10-30 续四十七：新增 `tools/frida_dump_labels.py`（直接读出场景里所有 label 文本）

`cocos2d::CCLabelTTF::getString @0x1f48c34` **已导出**，所以不需要 hook
`setString` —— 直接遍历场景树，对每个 `CCLabelTTF` 调 `getString()` 取出文本。

**用法**（配合前面可复现的状态）：
1. 渲染线程装 `TK_SceneLoading::create(0)` + `replaceScene`（见续四十五）
2. 立刻 `~/pkq-venv/bin/python -u tools/frida_dump_labels.py`
3. 输出里找 `TK_MessageBox3` 的标题/正文 → 就知道是哪个应答不对

**本轮跑时 `labels=0`**：客户端已不在 `TK_SceneLoading` 状态（上一轮结束后被重置），
**必须先重装 loading 场景再跑**，两次操作要紧接着做。

**注意**：`0x113aa08` 的 MessageBox3 构造点属于
`NSGameHelper::createDisableTouchLayer`（遮罩层顺带建框），**不是错误弹框的来源**；
真正弹框应看 `0x137c01c` 或 `0x148d4f0`。

### 2026-10-30 续四十八：`TK_SceneLoading::create(bool)` 的 bool 只能是 0

| 参数 | 结果 |
|---|---|
| `create(0)` | 场景装上，**cs_ 请求从 179 涨到 511**（加载非常活跃），但场景只有 2 个节点：`15TK_SceneLoading` + `14TK_MessageBox3`（**空壳，无子节点**），画面 non-black 3.2%（黑） |
| `create(1)` | **进程崩溃**（`pidof` 为空，`client not running`） |

**结论**：
1. `bool` 是"是否需要某前置数据"，传 `true` 会解引用未初始化的对象 → 崩。
   **只能用 `create(0)`**，与 `toEngerGame` 里 `mov w0,#0x0` 一致。
2. `create(0)` 状态下客户端确实在**疯狂拉数据（511 条请求）**，说明它没有真的"卡死"，
   而是**在等某个条件满足后才推进**；`TK_MessageBox3` 是空壳说明它还没被填充内容。
3. 画面黑 = 这个 loading 场景本身不画东西（资源没加载/进度 UI 由 MessageBox3 承担）。

**下一轮方向（更靠谱）**：
- **不要再用截图判断进度**，改用 **`initDataOnFrame @0x1e4914c`（0x914 字节）** 反汇编，
  找它检查的"完成条件"（通常是某个 `PM_*Manager` 的 `isLoaded()` 或计数器）。
- 同时**盯服务端日志的最后几条请求**：`tail -20 /tmp/pkq_srv.log` ——
  客户端停在哪个 `cs_*` 之后不再发，那一条就是它等待的应答。
  **这是最省力的定位法**（本轮 cs_=511 时未记录尾部，下轮务必先记录）。
- 服务端对某条 `sc_*` 应答内容不满足时，客户端可能**静默等待而不是弹框**，
  所以 MessageBox3 空壳是正常现象，不是错误提示。

**当前状态**：客户端已崩溃，下轮需 `restart_env.sh` + 重启客户端。

### 2026-10-30 续四十九：★ 加载停在 `cs_plane_equip_info`，且 session 反复重开

清空服务端日志后重来（`restart_env.sh` → `init successed` → 装 `TK_SceneLoading::create(0)`）：
```
cs_ 数量：135 → 138（**停止增长**）
session：34 → 35 → 36 → 37（**反复新建连接**）
最后几条：
  [net] session 37 open from 127.0.0.1
  [cs_plane_equip_info] (no params)
  [net] session 37 cmd=0x5b0b in=0B -> out=16B
  （之后无任何输出）
```

**两个可操作结论**：
1. **卡点是 `cs_plane_equip_info`（cmd `0x5b0b`）** —— 服务端回了个 16B 的
   通用空应答，客户端拿到后不再继续。**这是第一个要补真实字段的 handler。**
2. **session 反复新建（34→37）是不正常的** —— 正常应该在一条连接上跑完。
   怀疑某条应答让客户端认为连接失效而重连。**需要先排除这个**，否则补了字段也会反复重置。

**下一轮顺序**：
1. 先看 `src/generated_handlers.cpp` 里 `cs_plane_equip_info` 的实现和
   `sc_plane_equip_info` 的期望结构（客户端 `PM_PlaneManager::sc_plane_equip_info`）。
2. 用 `objdump -T | grep plane_equip_info` 找客户端解析函数，反汇编看它读哪些字段。
3. 补齐应答后再跑，观察 cs_ 是否继续增长。
4. 若仍重连，则查 `[net] session N open` 的触发原因（可能是心跳/超时/协议不匹配）。

**注意**：日志里出现了二进制内容（`grep` 报 "Binary file matches"），
说明某条应答把二进制写进了日志；下轮读日志用 `grep -a` 或 `strings`。

### 2026-10-30 续五十：`cs_plane_equip_info` 格式**完全正确**，卡点不在字段

客户端 `PM_PlaneEquipManager::sc_plane_equip_info @0x1b85cbc` 的读取顺序：
```
ReadUINT16 ×3
ReadUINT8  ×2
ReadUINT64 ×1
→ map insert (PlaneEquipKey → PlaneEquipSlot)
→ ItemManager::getItemDataByUID(u64)      ← 用刚读的 u64 查物品
```
服务端 `Handle_PM_PlaneEquipManager__cs_plane_equip_info` 写入：
```
WriteU16(0) ×3, WriteU8(0) ×2, WriteU64(0)   = 16 字节
```
**顺序、宽度、总长（16B）全部吻合** —— 日志里的 `out=16B` 就是它。

**所以 `cs_plane_equip_info` 不是问题所在**（至少格式没错）。唯一的可疑点：
`getItemDataByUID(0)` 传 0 查不到物品，若客户端不判空会崩/中断；
但这属于"内容"而非"格式"。

**真正的嫌疑回到 session 反复新建（34→37）**。下一轮必须查这个：
1. `grep -a "session" /tmp/pkq_srv.log | head -20` 看每次 open 前后发生了什么
2. 服务端是否在某条应答后关闭了连接（`close`/异常/长度不匹配）
3. 帧格式：`S->C: [u32 BE len][u8 kind][u16 BE cmd][payload]` ——
   **检查是否有 handler 写出的 payload 长度与 len 字段不一致**，这会让客户端解帧错位、
   认为连接失效而重连。**这是最可能的根因。**
4. 特别检查那些 `out=0B` 的命令：客户端会尝试读字段但读到 0 字节 → 越界/错位。

**结论**：不要再盯 `plane_equip_info`，转向「帧长度一致性 + 空应答（0B）」的排查。

### 2026-10-30 续五十一：★ 真正的循环是 `cmd=0x271d`，被重发 36 次

**先修正上一个判断**：session 36 之后"每个请求一个新连接"**不是重连循环**，
而是客户端按模块并行加载的正常行为（`cs_puzzle_info`→s36、`cs_plane_equip_info`→s37、
`cs_gerBook_info`→s38、`cs_gerPark_time`→s39…），请求在稳步推进。

**真正的死循环**（等待 40s 后观察）：
```
cs_ 数量 138 → 172（还在涨）
最后几条：
  [net] session 43 cmd=0x271d in=0B -> out=4B
  [net] session 43 cmd=0x271d in=0B -> out=4B     ← 连续重发
  [net] session 43 cmd=0x271d in=0B -> out=4B
  [net] session 43 cmd=0x271d in=0B -> out=4B

全日志中 cmd=0x271d 出现 36 次
```
**`0x271d`（十进制 10013）被反复请求，服务端回 4B，客户端不满意 → 立即重发**。
这就是"重复重连循环"的实际形态（同一 cmd 轮询），也是必须解决的那个 loop。

**下一轮（最直接）**：
1. 找 `0x271d` 对应哪个 handler：日志里**没有打印 `[cs_xxx]` 名字**，说明该命令的
   handler 不打印（或是我们没实现的通用应答）。在 `src/generated_handlers.cpp` 里
   搜 `0x271d` / 十进制 `10013`，或用客户端反查：
   `objdump -T build/libgame_fix12.so | grep -iE "cs_.*10013"` 不行，改用
   **在服务端 dispatch 表里按 cmd 值反查 handler 名**（`grep -rn "0x271d" src/`）。
2. 拿到 handler 名后用「handler 名 → 客户端类名」套路，反汇编客户端的 `sc_` 解析，
   补齐应答字段（4B 显然不够）。
3. 该循环消失后，客户端应继续加载并把 `cs_` 数量推过 511、直至 `toEngerGame`。

**这是当前唯一阻塞点**，且定位手段明确。

### 2026-10-30 续五十二：`0x271D` 是 `cs_account_heart`（心跳）—— 36 次是正常保活，不是死循环

```
src/generated_handlers.cpp:18917
dispatcher->Register(0x271D, "cs_account_heart", Handle_cocos2d__cs_account_heart);
```
**再次修正**：40 秒内 36 次心跳（约每秒 1 次）是**正常的保活频率**，
不是重试循环。所以「重复循环」这个判断也要撤回。

**真正的事实**：客户端把能发的模块请求都发完了（`cs_` 数停在 ~172），
之后就只剩心跳 —— 说明它**在等一个我们没发的应答，或者等某个内部条件**
（比如 `initDataOnFrame` 的计时/进度），而不再主动请求。

**下一步（改变思路）**：
1. 心跳应答内容值得检查 —— `sc_account_heart` 期望什么字段？如果它要求回显
   时间戳/服务器时间，而我们回 4 字节 0，可能客户端认为"服务器时间无效"而不推进。
   `objdump -T build/libgame_fix12.so | grep account_heart` 找客户端解析函数。
2. 更可能的是：**`initDataOnFrame @0x1e4914c`（0x914 字节）** 里的完成条件。
   反汇编它，找判断跳转（`cbz/cbnz/cmp`）以及它读的 `PM_*Manager` 成员。
3. 也可直接 hook `TK_SceneLoading::toEngerGame @0x1e49d58` 看它**是否被调用过**
   —— 若从未调用，说明条件永远不满足；若有调用但崩了，说明数据不完整。

**推荐先做 3**（最快、成本最低）：hook 一下就知道 toEngerGame 到底有没有被触发。

**本轮连续两次修正判断**（session 重连、0x271d 循环），教训：
**看到重复日志先确认频率是否符合正常协议行为，再判定为异常。**

### 2026-10-30 续五十三：`toEngerGame` 从未被调用；强制调用时崩在 `PM_LayerCommand` 构造

**hook `TK_SceneLoading::toEngerGame @0x1e49d58` 8 秒**：
```
scene=15TK_SceneLoading
calls=0                    ← ★ 从未被调用
```
即加载的"完成条件"**永远不满足**，`toEngerGame` 是死代码路径（至少在当前数据下）。

**在渲染线程强制调用 `toEngerGame(currentScene)`**：
```
calling toEngerGame on 0x7d59fbdc90
ERR Error: access violation accessing 0x38      ← 与裸调 scene(1) 完全相同的崩溃
non-black 13.71%（画面有轻微变化，可能弹了崩溃框）
服务端 cs_ 仍为 172
```

**`TK_SceneMain::scene(bool) @0x1e5039c` 的开头**：
```
CCScene::create()
new (0x1f8)                        ← 504 字节
PM_LayerCommand::PM_LayerCommand() @0x13fec70
vtable+0x40 → init()               ← 返回 0 就跳过
```
**崩溃点就在 `PM_LayerCommand` 的构造/init 里** —— 它需要一批 `PM_*Manager`
单例的数据，而其中有某个还是空的（访问 `0x38` 是对象内偏移）。

**下一轮（收尾链路）**：
1. `objdump -d --start-address=0x13fec70 --stop-address=0x13fed40` 看
   `PM_LayerCommand` 构造里取哪些 `getInstance()`，逐个检查是否为空。
2. 找到空的 `PM_*Manager` 后，回到服务端看哪个 `cs_*` 负责填充它
   （对照 172 条请求清单，找出**没被请求**的那个）。
3. 补齐该 `cs_*` 的应答 → `PM_LayerCommand` 能构造 → `TK_SceneMain` 建成 → **M5 达成**。

**当前的判断**：加载不是"卡在某个应答"，而是**客户端认为数据齐了（所以只发心跳），
但主城 UI 层需要的一个 Manager 没人填充**。这意味着某个 `cs_*` 我们返回了
"空但合法"的数据，客户端接受了，却没拿到真正的内容。

### 2026-10-30 续五十四：崩溃不在 `PM_LayerCommand` 构造函数体内（重要限制）

`PM_LayerCommand::C2Ev @0x13fec70` 里**没有** `[x?, #0x38]` 形式的访问，
说明 `access violation accessing 0x38` **不发生在构造函数体**，而在它之后：
`0x1e503d0` 的 `vtable+0x40 → init()`，或 CCB 资源加载
（`onAssignCCBMemberVariable` / `TK_LayerWindow` 构造）。

**由此得到一个必须记录的限制**：
我们用 frida 强制 `TK_SceneLoading::create(0)` 再强制 `toEngerGame()`，
**跳过了正常的资源加载/CCB 解析流程**。所以 `TK_SceneMain` / `PM_LayerCommand`
崩在 `0x38` **可能只是"我们走的是非正常路径"造成的**，不一定是服务端数据缺失。

**下一轮必须先做一个对照实验**（否则会一直在错误方向上补协议）：
- **对照组**：让客户端走**完全自然**的流程（不挂任何 frida），
  从启动一直等到它自己停住，然后 `tail -30 /tmp/pkq_srv.log` 看它自然请求到哪。
  如果自然流程也不会进主城，才继续查数据缺失；如果自然流程能进，则说明
  frida 强制路径本身就是问题。

**当前所有结论的前提**：`TK_SceneLoading` → `toEngerGame` 这条链是**frida 强制**出来的，
它的行为不能代表客户端正常流程。这一点在续四十五~五十三里没有说清，现在补上。

**建议**：下轮先做"自然流程能走多远"的基线测试，再决定后续方向。

### 2026-10-30 续五十五：★ 对照实验结果 —— 自然流程一个协议请求都不发

不挂任何 frida、清空服务端日志、冷启动 110 秒后：
```
cs_ 协议请求数 = 0
服务端日志里只有 HTTP：
  GET  /<productCode>-<channel>.html   -> 200
  POST /v1/api/init                    -> 200
  POST /v1/system/init                 -> 200
  POST /v1/system/getNotice            -> 200
  POST /v2/users/checkVersion
logcat: init successed, go to : TK_SceneServerList
截屏:   non-black 88.33%（登录背景正常渲染）
```

**这是本会话最重要的对照结论**：
1. **自然流程只走 HTTP（QuickSDK 初始化），从不打开游戏 TCP 协议连接。**
   之前所有 `cs_*`（179 / 511 / 172 条）**全部来自 frida 强制
   `TK_SceneLoading::create(0)`**，因为 `TK_SceneLoading::cs_account_login`
   会自己发登录。
2. 结合续三十九（`tableCellTouched` 是空 `ret`）：**客户端根本没有"点服务器→登录"
   这条路径**，所以它停在服务器列表、零协议请求。
3. 因此**历史里程碑 M3/M4 描述的行为（客户端自主发 cs_version/cs_account_login）
   在当前 fix12 上并不成立** —— 需要重新核实（可能是更早的 fix11 + auto-login patch
   时期的现象）。

**推论（下一步方向）**：
既然 `TK_SceneLoading` 能自己完成登录+拉数据（511 条），那么
**"进入主城"的唯一缺口就是 `TK_SceneMain` 构造所需的数据**。
而那个 `0x38` 崩溃可能确实是我们跳过正常资源加载导致的（续五十四）。

**建议下一轮**（成本从低到高）：
1. **让 `TK_SceneLoading` 自然完成**：强制装上后**不去调 toEngerGame**，
   耐心等 3~5 分钟，看它是否会自己转场（本轮只等了 40s）。
2. 若一直不转场，再查 `initDataOnFrame` 的完成条件。
3. 最后才考虑"主城数据缺失"方向。

**方法论教训（已第三次修正判断）**：本轮对照实验证明，
**之前关于"加载卡在某个应答"的所有推断都建立在 frida 强制路径上**，
不能代表客户端真实行为。**先做对照，再下结论。**

### 2026-10-30 续五十六：装 loading 后等 3 分钟 —— 仍不转场（结论：会永久停在 loading）

```
装 TK_SceneLoading → loading=0x7d59fc1f10 / installed
等 200 秒（不碰 toEngerGame）：
  cs_ 请求数 = 204（已停止增长）
  场景 = 15TK_SceneLoading（**仅 1 个节点**，之前的 TK_MessageBox3 已消失）
  截屏 non-black 13.71%
```

**结论**：
1. `TK_SceneLoading` **不会自己转场**，等多久都不会。缺的是一个外部触发或一个永不满足的条件。
2. `TK_MessageBox3` 会自己消失（不是错误提示，可能是"加载中"提示），
   所以它**不是错误信号**，之前把它当错误框追是弯路。
3. 加载数据在 ~204 条处饱和，说明**服务端该给的都给了**（或客户端放弃了剩余请求）。

**至此 M5 的完整诊断**：
```
自然流程：HTTP init → TK_SceneServerList → 【死路：tableCellTouched 是 ret】
强制路径：TK_SceneLoading::create(0) → cs_account_login → 204 条数据
        → 【停住，toEngerGame 永不调用】
        → 强制 toEngerGame() → 【崩在 PM_LayerCommand 的 0x38】
```

**下一轮唯一有希望的方向**：反汇编 `TK_SceneLoading::initDataOnFrame @0x1e4914c`
（0x914 字节），找它判断"加载完成"的具体条件（哪个计数/哪个 Manager 的哪个标志），
然后在 frida 里**直接把那个条件改成满足**，看是否触发 `toEngerGame`。

具体做法：hook `initDataOnFrame`，在 onEnter 里 dump 对象的关键偏移，
或用 `Memory.scan` 找计数器；找到后 `ptr.write()` 强制置位。

**这是绕过"崩在 PM_LayerCommand"的可行方式** —— 因为只要 `toEngerGame`
在**数据真正就绪**时被调用，`PM_LayerCommand` 就不会崩。

### 2026-10-30 续五十七：★★ 转场发生在 `TK_SceneLoading::tick(float)`，不是 `toEngerGame`

`TK_SceneMain::scene` 在全文只被调用 **2 次**：
```
0x1e49c90   ← 在 TK_SceneLoading::tick(float) @0x1e49a60 里  ★ 真正的转场点
0x1e49d6c   ← 在 toEngerGame @0x1e49d58 里（而 toEngerGame 全文无调用者 = 死代码）
```

**`tick` 里的关键代码**：
```
1e49bfc: bl   TK_GameInfo::GetConfigValue(Ss, t, Ss)   ← 读配置
1e49c14: ldr  x2, [sp, #0x60]
1e49c18: ldr  x1, [x19, #0x928]        ← ★ TK_SceneLoading 的 +0x928 成员
1e49c1c: sub  x0, x2, #0x18
1e49c20: cmp  x0, x1
1e49c24: b.ne 0x1e49d28                ← 不相等就跳过转场
```

**判断**：`tick` 每帧比较某个节点/状态与 `[this+0x928]` 是否一致，
一致才走 `TK_SceneMain::scene`。**`+0x928` 就是"加载完成"的标志位或当前阶段索引。**

**下一轮（最直接）**：
1. hook `TK_SceneLoading::tick @0x1e49a60`，在 onEnter 里读 `this+0x928`
   以及 `sp+0x60` 处参与比较的值，**打印出来就能知道卡在哪个阶段**。
2. 若 `+0x928` 是阶段索引，可以直接 `write` 成期望值，让 `tick` 走进转场分支 ——
   **这比强制 `toEngerGame()` 好，因为这是客户端自己的正常转场路径，
   `PM_LayerCommand` 不会因为跳过初始化而崩。**
3. 也可先看 `TK_SceneLoading::init(float)` 里哪个字段被写进 `+0x928`。

**这是本会话找到的最有希望的一条路**：走 `tick` 的正常分支，而不是硬调死代码。

### 2026-10-30 续五十八：★★★ 根因确认 —— `[TK_SceneLoading + 0x928]` 是空指针

hook `TK_SceneLoading::tick @0x1e49a60`（每帧调用）打印成员：
```
tick this=0x7d59fc1f10  ptr928=0x0  val928=0
（连续 4 帧全部为 0）
```

**这就是为什么永远不转场**：`tick` 里
```
ldr  x1, [x19, #0x928]     ← x1 = 0（空）
cmp  x0, x1
b.ne 0x1e49d28             ← 0 != 期望值 → 永远跳过转场
```
`+0x928` 是一个**从未被创建的对象/节点**（加载完成标志、或等待加载的子场景）。

**下一轮（最后一步）**：
1. 找**写入** `TK_SceneLoading+0x928` 的地方：以 `TK_SceneLoading` 为 `this` 的
   `str x?, [x?, #0x928]`。建议在 frida 里 hook `tick`，用
   `Memory.scan` / 逐帧比对谁把这个字段从 0 改成非 0；
   或反汇编 `TK_SceneLoading::init @0x1e4a2ac` 与 `initDataOnFrame @0x1e4914c`
   找 `str ..., #0x928`（用 `grep "#0x928"` 在 0x1e48xxx–0x1e4bxxx 范围内找不到，
   说明写入发生在**别的对象**上再赋给本字段，或由回调设置）。
2. 找到后确认它依赖哪个 `cs_*` 应答 → 服务端补齐 → `+0x928` 非空 →
   `tick` 走进转场 → **M5 达成**。
3. **快速验证路线**：既然 `+0x928` 只用于比较，可以尝试
   `obj.add(0x928).writePointer(<期望值>)`。但 `x0` 那边是 `sp+0x60` 的派生值，
   需要先 hook 打印 `sp+0x60` 才能知道该写什么 —— **下轮先打印这个值**。

**本会话到此为止的完整根因链**：
```
cocos 黑屏 ← Metal GPU          → 已修（swiftshader）
UI 点不动 ← tableCellTouched=ret → UI 路径不存在，必须走协议/场景注入
登录后停服务器列表 ← +0x928 为空 → tick 永不转场 ★ 当前根因
```

### 2026-10-30 续五十九：撤回「`+0x928` 是转场门槛」的判断

实测 `tick` 每帧的两个关键值：
```
sp+0x60 = 0xa0ddb01c     （32 位量存在 64 位槽里，像 hash / CCB 名称标识）
sp+0x70 = 0x7c73c39960   （堆指针）
```
而 `[TK_SceneLoading+0x928] = 0`。

`tick` 里的比较是 `x0 = [sp+0x60] - 0x18` 与 `[this+0x928]` 比，
**`b.ne 0x1e49d28` 跳到的目标 0x1e49d28 仍在 `tick` 函数体内**
（`tick` 范围 0x1e49a60–0x1e49d58），所以这**不是"跳过转场"的分支**，
只是 `tick` 内部的普通容器查找/比较。

**撤回续五十八的结论**：`+0x928` 为空不足以证明它是转场门槛，
`0x1e49c90` 的 `TK_SceneMain::scene` 调用是 `tick` 某条路径的终点，
**需要重新定位它的真正前置条件**（从 `0x1e49c90` 往回找支配它的分支）。

**下轮做法（重新开始这一小步）**：
1. 反汇编 `tick` 全长（0x1e49a60–0x1e49d58，约 0x2f8 字节），找出
   **能到达 0x1e49c90 的所有路径**，以及每条路径上的条件判断。
2. 优先找形如 `cmp ...; b.eq/b.ne` 且目标是 `0x1e49c90` 附近的那些分支。
3. 用 frida hook 打印这些条件涉及的值，判断哪条不满足。

**教训（本会话第五次修正判断）**：**看 `b.ne` 的目标地址时，必须先确认它是否
仍在同一函数内**。我把它当成"跳过转场"，实际上它只是函数内的普通跳转。
这个错误比之前的更基础 —— 值得记住。

### 2026-10-30 续六十：`tick` 的转场块入口是 `0x1e49c50`，有 3 条进入路径

`tick`(0x1e49a60–0x1e49d58) 里 `TK_SceneMain::scene` 调用在 `0x1e49c90`，
它所在的块从 **`0x1e49c50`** 开始。跳到 `0x1e49c50` 的分支共 3 条：
```
0x1e49b00: b.le  0x1e49c50     ← 浮点比较（s 寄存器）结果为 <= 时进入
0x1e49b08: cbz   w0, 0x1e49c50 ← w0 == 0 时进入
0x1e49cf0: b.gt  0x1e49c50     ← 浮点比较结果为 > 时进入
```
`0x1e49b00` 的 `b.le` 最像**加载进度/计时器**判断（cocos 的 `tick(float dt)` 累积时间）。

**下轮（很具体）**：反汇编 `0x1e49ae0–0x1e49b50`，看
- `0x1e49b00` 前面对比的两个浮点寄存器（大概率是 `fTotalTime` 与某阈值，
  或进度 `p` 与 `1.0`）
- `w0` 来自哪个函数调用（`0x1e49b08` 前的 `bl`）
然后 hook `tick` 打印这两个浮点值 —— **就知道加载进度停在多少**。

**这是继续推进 M5 的正确切入点**，且观测成本极低（hook 一次即可）。

### 2026-10-30 续六十一：★★★ 找到加载阶段计数器 `[TK_SceneLoading+0x188]`（与 17 比较）

`tick` 里决定走向的**真实条件**（`0x1e49af8` 起）：
```
1e49af8: ldr   w0, [x20, #0x188]     ← ★ 加载阶段计数器（int）
1e49afc: cmp   w0, #0x11             ← 与 17 比较
1e49b00: b.le  0x1e49c50             ← stage <= 17 → 进入 0x1e49c50 块
1e49b04: ldrb  w0, [x20, #0x18e]     ← ★ 另一个标志（byte）
1e49b08: cbz   w0, 0x1e49c50         ← flag == 0 → 也进 0x1e49c50
1e49b0c: ldrb  w0, [x20, #0x18c]     ← 第三个标志
1e49b10: cbnz  w0, 0x1e49cb4         ← 非 0 → 走 0x1e49cb4
1e49b14: bl    TK_Message::removeALLMessage()
```

**两个可观测的成员**：
- `+0x188`：int，加载阶段/剩余项计数，**阈值 17**
- `+0x18e`：byte，完成标志
- `+0x18c`：byte，另一标志

**下轮（一条命令就能出结果）**：hook `tick @0x1e49a60`，
```
send('stage='+this.context.x0.add(0x188).readS32()
   +' f18e='+this.context.x0.add(0x18e).readU8()
   +' f18c='+this.context.x0.add(0x18c).readU8());
```
打印十几帧，看 `stage` 停在哪、两个 flag 是 0 还是 1。
- 若 `stage > 17` 且 `+0x18e == 1` → 走的是 0x1e49cb4 分支（另一条路，需继续看）
- 若 `stage <= 17` → 已进转场块，说明问题在块内更深处（0x1e49c50 之后到 0x1e49c90 之间）

**这一步把"不知道卡在哪"变成了"读三个整数/布尔值"。**

### 2026-10-30 续六十二：★★★ 真正的进入点 = `PM_LoadingManager::onEnterGame()` @0x18d9774

**实测 tick 的三个字段每帧都是 `seq=1 f18e=1 f18c=0`** —— 即 `seq=1 <= 17`，
所以 `0x1e49b00` 的 `b.le 0x1e49c50` **确实被走了**。

**但 `0x1e49c50` 不是转场块，而是函数退出前的收尾**（0x1e49c64–0x1e49c78
恢复寄存器 + `ret`）。真正的进入块在 **`0x1e49c7c`**：
```
1e49c7c: bl   PM_LoadingManager::getInstance()   @0x18d9680
1e49c80: bl   PM_LoadingManager::onEnterGame()   @0x18d9774   ← ★★★ 进入游戏
1e49c84: bl   CCDirector::sharedDirector()
1e49c88: mov  x20, x0
1e49c8c: mov  w0, w19
1e49c90: bl   TK_SceneMain::scene(bool)          @0x1e5039c   ← 建主城
```

**进入条件是 `0x1e49b40: cbnz w0, 0x1e49c7c`** —— 即 `0x1e49b40` 处的 w0 必须非 0。
（`0x1e49b40` 之前是 `0x1e49b0c: ldrb w0,[x20,#0x18c]` 和
`0x1e49b10: cbnz w0, 0x1e49cb4` 等分支链。）

**而且发现了一个新的关键类：`PM_LoadingManager`**（`getInstance @0x18d9680`、
`onEnterGame @0x18d9774`）。它是加载流程的管理者，**比 `TK_SceneLoading` 更接近根**。

**下轮（明确且短）**：
1. hook `0x1e49b40` 或直接在 `tick` 里判断 w0 来源 —— 看 `0x1e49b28–0x1e49b40`
   之间哪条路径被走、w0 是什么。
2. **直接调用 `PM_LoadingManager::getInstance()->onEnterGame()`**（`0x18d9774`），
   **在渲染线程**。如果它自己会完成"设数据 + 建主城"，那 M5 就成了。
3. 反汇编 `PM_LoadingManager::onEnterGame`（先查它大小）看它做什么 ——
   很可能就是"把加载好的数据灌进各 Manager"的收尾函数。

**这是本会话最接近 M5 的发现。**

### 2026-10-30 续六十三：最终门槛 `[+0x18d]` 实测为 0；置 1 后仍未转场

**实测**：
```
hook tick, 每帧读 [TK_SceneLoading+0x18d] → f18d=0（一直为 0）
第 60 帧把它写成 1 → 'set f18d=1'
结果：cs_ 仍 204，non-black 仍 13.71%，场景仍 15TK_SceneLoading，进程存活(pid 11619)
```

**`0x1e49b3c` 的上下文（完整的门槛逻辑）**：
```
1e49b28: bl  SocketClient::getInstance()          @0x112a268
1e49b2c: mov w1, #0x2
1e49b30: bl  SocketClient::canAutoConnect(int)    @0x1129f1c   ← 检查能否自动重连
1e49b34: mov x0, x20
1e49b38: bl  CCNode::unscheduleAllSelectors()     @0x1f2c5c4
1e49b3c: ldrb w0, [x20, #0x18d]                   ← ★ 最终门槛字节
1e49b40: cbnz w0, 0x1e49c7c                       ← 非 0 → onEnterGame + TK_SceneMain
```

**置 1 无效的可能原因**（下轮逐个排除）：
1. 字节在**别处每帧被重置为 0**（写入者优先级更高）→ 需 hook 写入点
2. 写入发生在 `ldrb` **之后同一帧**，下一帧又归零 → 需在**分支点**（0x1e49b40）
   用 `Interceptor.attach` 的 `onEnter` **直接改 `this.context.x0`（PC）** 跳到
   `0x1e49c7c`，绕过这个判断
3. `canAutoConnect(2)` 返回 false 导致 socket 状态异常，即使进块也会失败

**下轮最短路径**：在 `0x1e49b40` 处 `Interceptor.attach`，
`onEnter` 里直接 `this.context.pc = base.add(0x1e49c7c)`，强制走进入块 ——
这比改数据更可靠，且不依赖字段何时被写。

---

## 本会话最终结论（供后续接手）

### 已确证
1. **cocos 黑屏根因 = Metal GPU 后端** → `-gpu swiftshader_indirect` 修复
2. **`TK_SceneServerList::tableCellTouched` 是 4 字节 `ret`** → 客户端没有
   "点服务器→登录"的 UI 路径；之前多轮触摸/浮层排查方向错误
3. **自然流程零协议请求**（只走 HTTP SDK init）；所有 `cs_*` 均来自 frida 强制
   `TK_SceneLoading::create(0)`
4. **加载链路**：`TK_SceneLoading::create(0)` → `cs_account_login` →
   204 条 `cs_*`（服务端零 unhandled）→ `tick` 判断转场
5. **转场点**：`tick@0x1e49a60` 的 `0x1e49c7c` 块 →
   `PM_LoadingManager::onEnterGame()@0x18d9774` → `TK_SceneMain::scene(true)@0x1e5039c`
6. **门槛**：`[TK_SceneLoading+0x18d] != 0`（当前恒为 0）
7. `toEngerGame@0x1e49d58` 是**死代码**（全文无调用者）

### 已撤回
- `+0x928` 是转场门槛、`0x271d` 死循环、session 反复重连、
  M3/M4「客户端自主登录」在 fix12 上不成立、`flag2=1` 可直接进主城

### 关键地址
```
TK_SceneLoading::create     0x1e48ff8   init 0x1e4a2ac
TK_SceneLoading::tick       0x1e49a60   门槛 ldrb [x20,#0x18d] @0x1e49b3c
                                       进入块 0x1e49c7c
PM_LoadingManager::getInstance  0x18d9680   onEnterGame 0x18d9774
TK_SceneMain::scene(bool)   0x1e5039c
TK_SceneServerList::create  0x1e58290  tableCellTouched 0x1e57c78 (ret)
CCDirector::drawScene       0x1f36748  replaceScene 0x1f35c9c
```

### 工具
`tools/` 下：`restart_env.sh`、`frida_goto_serverlist.py`、`frida_goto_maincity.py`、
`frida_dump_scene.py`、`frida_dump_labels.py`、`frida_find_table_delegate.py`、
`frida_list_menu_items.py`、`frida_activate_server.py`、`frida_probe_*.py`

### 2026-10-30 续六十四：★★★ 真相 —— `seq=1` 时 `tick` **提前 return**，永远到不了进入块

在 `0x1e49b40` 挂 hook 强制改 PC → **hook 一次都没触发**（14 秒内 <300 次）。

**原因（对比 `0x1e49b00`）**：
```
0x1e49af8: ldr   w0, [x20, #0x188]    ← seq
0x1e49afc: cmp   w0, #0x11            ← 与 17 比
0x1e49b00: b.le  0x1e49c50            ← seq <= 17 → 跳到 0x1e49c50
0x1e49c50: ... 恢复寄存器 ...
0x1e49c78: ret                        ← ★ 直接返回！tick 这一帧就结束了
```
**`0x1e49c50` 是函数收尾块，不是转场块。** 所以 `seq <= 17` 的语义是
**"加载还没开始/没推进，本帧什么都不做，直接返回"**。

**因此 M5 的真正阻塞 = `[TK_SceneLoading+0x188]`（seq）恒为 1，从不增长。**
只有 `seq > 17` 时才会继续执行到 `0x1e49b04` 之后的流程（检查 `+0x18e`、
`canAutoConnect(2)`、最终 `+0x18d`），才可能进入 `0x1e49c7c` 的主城块。

**下轮（非常明确）**：
1. **找谁写 `+0x188`**：在 `0x1e4xxxx` 范围内搜 `str w?, [x?, #0x188]`，
   或在 frida 里 hook `tick` 时用 `MemoryAccessMonitor` 监视该地址的写入。
2. 追踪这个计数的来源 —— 极可能在 `initDataOnFrame`（每帧发一批 `cs_*`）
   完成后 `++`，或由某个 `sc_*` 应答增加。
3. **最快的验证**：hook `tick`，把 `[+0x188]` 写成 18（>17），看是否立刻走
   `0x1e49b04` 之后的流程并进入主城。

**这一步是整条链的钥匙**：`seq` 停滞 = 加载流程根本没开始跑它的阶段机。

### 2026-10-30 续六十五：`+0x188` 的写入点不在 `TK_SceneLoading` 自身代码里

全库搜 `str w?, [x?, #0x188]` 只有 6 处，**没有一处在 `0x1e48xxx`–`0x1e4bxxx`
（`TK_SceneLoading` 的地址范围）**：
```
1090518 / 11286ec / 1266da0 / 126cd74 / 134e290 / 1812bc8
```
说明：
1. `+0x188` 很可能是**基类成员**（`CCLayer`/`TK_SceneBase`），由基类或外部代码写；
2. 或者写入用了**非字面偏移**（`add x?, x?, #0x188` 后再 `str`）；
3. 或者它由 `memset`/`memcpy` 初始化，之后再也不改 —— **这与"恒为 1"矛盾**，
   所以更可能是经由指针别名写入。

**下轮最快的办法（不改代码、只看运行）**：
```js
// hook tick，用 MemoryAccessMonitor 监视 this+0x188 的写入
MemoryAccessMonitor.enable([{base: obj.add(0x188), size: 4}], {
  onAccess: function (d) { send('write from ' + d.from); }
});
```
或简单地**每帧读取并在变化时打印调用栈**（`Thread.backtrace`）——
但注意约束：**不要在高频函数里调 backtrace**（会改时序）。
改用：只在值变化的那一帧调一次 backtrace，且只调一次。

**或者绕过根因直接验证可行性**：
hook `tick`，把 `[+0x188]` 写成 18，观察是否推进 —— 这一步能确认
"seq 就是唯一阻塞"，从而决定后续是修数据还是修流程。
**建议先做这个（成本最低、信息量最大）。**

---

## 交接说明（会话结束）

本会话把 M5 从"完全未知"推进到：**一个 int 字段 `TK_SceneLoading+0x188` 恒为 1**。
完整链路、地址表、工具清单见续六十三的交接段落。

**下轮第一件事**：
```bash
# hook tick @0x1e49a60，把 this+0x188 写 18，看是否进主城
```
若进了 → M5 达成，随后把该写入脚本化为 patch_so.py 的静态补丁。
若没进 → 继续看 `0x1e49b04` 之后的 `+0x18e` / `canAutoConnect(2)` / `+0x18d` 三个条件。

### 2026-10-30 续六十六：★ 把 `seq` 写成 18 → 阶段机真的跑起来了，但随后崩溃

```
hooked
seq before=1
（第 10 帧后每帧写 this+0x188 = 18）
结果：客户端崩溃（pidof 为空，frida 报 "client not running"）
      cs_ 从 204 → 210（**多了 6 条请求**，说明阶段机确实推进了）
      截屏 non-black 100%（app 已死，画面是桌面/其他）
```

**结论（关键）**：
1. **`seq`（`+0x188`）确实是转场/阶段机的大门** —— 写成 18 后客户端立刻又发了
   6 条 `cs_*`，证明 `0x1e49b04` 之后的流程真的被执行了。
2. **但随后崩溃** —— 说明后续阶段依赖的数据不完整（某个 `sc_*` 应答内容不足），
   或某些初始化被我们跳过。
3. 因此 M5 的路径变为：**先补齐那 6 条新请求对应的服务端应答**，
   再让 `seq` 自然增长（而不是硬写 18）。

**下轮做法（很具体）**：
1. 记录那 6 条新增请求是哪几个：`tail -20 /tmp/pkq_srv.log`（本轮 cs_ 204→210）。
2. 逐个把它们的应答补成客户端期望的结构（用「handler 名 → 客户端类名 →
   `sc_*` 解析函数反汇编」的成熟套路）。
3. 补齐后重试；若崩溃点后移，继续补 —— 直到 `seq` 能靠客户端自己增长过 17。

**另一个必须查的问题**：`seq` 为什么**恒为 1**？如果它本该由
`initDataOnFrame` 每次成功回调 `++`，那说明该回调从未被触发 ——
**这比崩溃更根本**。下轮应先确认 `initDataOnFrame` 是否被调用过（hook 一下即可）。

**当前状态**：客户端已崩溃，需 `restart_env.sh` + 重启。

### 2026-10-30 续六十七：★★ `initDataOnFrame` 跑了 106 次，但 `seq` 不增长

环境恢复 → `init successed` → 装 `TK_SceneLoading::create(0)` →
hook `initDataOnFrame @0x1e4914c` 6 秒：
```
hooked
initDataOnFrame calls=106      ← ★ 每帧都在跑
（而 [TK_SceneLoading+0x188] 恒为 1，实测见续六十三）
```

**结论**：`initDataOnFrame` **确实在运行**（约每帧一次），但它内部
**推进 `+0x188` 的条件永远不成立**。

**这把问题定位到 `initDataOnFrame` 内部的一个具体判断**：
它每帧发一批 `cs_*`（已实测：`cs_item_bag` / `cs_item_equip` / `cs_item_use_info` /
`cs_daily_get_list` / `cs_plane_item_equip` / `cs_largefight_item_equip` /
`cs_item_decompose_*` / `cs_hist_get_list` / `cs_mail_unread_num` / `cs_role_info`），
但**永远在等某个应答/条件**，等不到就不 `++seq`。

**下轮（最后一段路，明确）**：
1. 反汇编 `initDataOnFrame` 里对 `str w?, [x?, #0x188]` 的位置 ——
   虽然全库搜不到该偏移的写入（续六十五），但可以在 `initDataOnFrame`
   范围内搜 `+= 1` 的加法（`ldr w?, [x?,#0x188]; add w?, w?, #1; str w?, [x?,#0x188]`
   经寄存器间接写入，所以静态搜不到字面偏移）。
2. 或在 frida 里 hook `initDataOnFrame`，用 `MemoryAccessMonitor` 监视
   `TK_SceneLoading+0x188`（只需监视这一个地址，开销可接受）。
3. 找到条件后，反推它依赖哪个 `sc_*` 字段 → 服务端补齐。

**当前 M5 状态**：加载每帧在跑、发出 204+ 条请求、服务端零 unhandled，
但客户端内部的"加载完成"判断永不成立。**这是内容层问题，不是流程层问题。**

**注意**：本轮结束后客户端仍在 `TK_SceneLoading` 状态存活，
可直接 hook 而无需重启（省 2 分钟）。

### 2026-10-30 续六十八：★★★ `+0x188` 只在初始化时写一次（`0x1e48fc0`），此后永不改变

在 `TK_SceneLoading` 代码范围（0x1e48000–0x1e4c000）内搜 `#0x188 / #0x18d / #0x18e`：
```
1e48fac: strb w19, [x20, #0x18e]     ← 写 +0x18e（byte 标志）
1e48fc0: str w19, [x20, #0x188]      ← ★ 唯一的 +0x188 写入（int）
1e489a8: strb wzr, [x19, #0x18e]     ← clearData 里清 0
1e49240: strb w0, [x20, #0x18e]
1e49a90: ldr  w1, [x20, #0x188]      ← tick 里读
1e49af8: ldr  w0, [x20, #0x188]      ← tick 里读
1e49b04: ldrb w0, [x20, #0x18e]      ← tick 里读
```

**关键结论**：
1. `+0x188` 与 `+0x18e` 在 **`0x1e48fac` / `0x1e48fc0` 被同一个寄存器 `w19` 一起写入**，
   位置在 `create @0x1e48ff8` **之前**（即某个初始化函数里）。
2. **此后 `+0x188` 再没有任何写入点** —— 它**不是一个会增长的计数器**，
   而是**一次性设定的模式/状态值**。
3. 所以"等它涨过 17"是错误方向。`seq` 恒为 1 是**设计如此**，不是故障。

**重新解读 `tick` 的判断**：
```
cmp w0, #0x11        ; w0 = seq = 1
b.le 0x1e49c50       ; 1 <= 17 → 跳到收尾块 → ret
```
如果 `seq` 恒为 1，那 `b.le` **永远成立** → `tick` **永远提前返回**。
只有 `seq > 17` 才会继续。**但我们已实测 `seq` 只被写一次为 1。**

**两种可能（下轮二选一）**：
- **A**：`seq` 本该是"当前加载的第几批"，由**别的类**（如 `PM_LoadingManager`）
  通过指针别名写入。查 `PM_LoadingManager` 里对某个成员 +0x188 的写入。
- **B**：`0x1e48fc0` 的写入本该在**每次阶段推进时**被调用（即那个初始化函数
  会被反复调用）。检查 `0x1e48d28`–`0x1e48ff8` 这段函数（含 0x1e48fac/0x1e48fc0）
  的**调用者有几个**。

**下轮第一条命令**：
```bash
/usr/bin/objdump -T build/libgame_fix12.so | awk '$1>="0000000001e48d00" && $1<="0000000001e49000"'
```
（确认 0x1e48fc0 所属函数名，再查它的调用点）

### 2026-10-30 续六十九：写 `+0x188` 的函数是 `TK_SceneLoading::initData @0x1e48d28`

```
1e48f98: bl  SocketClient::registerResponseObject(int, CCObject*, SEL, CCNode*, void*)
1e48f9c: bl  TK_NotificationManager::getInstence()
1e48fa0: bl  TK_NotificationManager::removeTips()
1e48fa4: str w19, [x20, #0x190]      ← 另一个成员
1e48fac: strb w19, [x20, #0x18e]     ← 标志
1e48fb4: bl  TK_Message::sharedTK_Message()
...
1e48fc0: str w19, [x20, #0x188]      ← ★ seq
```

**`initData` 的职责**：注册协议应答回调（`registerResponseObject`）、清提示、
设定 `+0x188/+0x18e/+0x190` 三个初始状态。

**因此 `seq=1` 是 `initData` 设定的初始值，语义不是"进度"，而是
"当前加载模式/阶段编号的初始档位"。**

**`tick` 的 `cmp w0,#0x11; b.le → ret` 真实语义**：
`if (mode <= 17) { /* 本模式不做阶段推进，直接返回 */ }`。
而要让 `mode` 变成 >17，需要**某个应答回调改它**，或在另一个模式里被设成更大的值。

**下一轮（最后一段，明确）**：
1. 反汇编 `initData` 里 `registerResponseObject` 的参数 ——
   **第二个参数是注册的 `sc_*` 命令号**（`int`），把这一串命令号列出来，
   就知道 `TK_SceneLoading` 在等哪些应答。
2. 这些应答的解析函数（`onServerMsgRecv @0x1e4abdc`）里应该有一个会改 `+0x188`。
   反汇编 `onServerMsgRecv`（0x990 字节）找 `str ..., [x?, #0x188]` 的**间接写法**
   （先 `add x?, x?, #0x188` 再 `str`）。
3. 找到后确定是哪个 `sc_*`，把服务端该应答补成"触发推进"的内容。

**当前 M5 状态**：`initData` 已跑、204+ 条请求已发、应答回调已注册，
但触发"mode > 17"的那个应答条件未满足。**这是最后一个未知点。**

### 2026-11-02 续七十：`+0x188` 的真相与 M5 的三个协议缺口

**推翻续六十八/六十九的前提**：`initData` 的 `str w19,[x20,#0x188]` 里 `w19=0`
（`mov x19,#0`），只是清零。真正的递增在 `onServerMsgRecv @0x1e4abdc`：

```
0x1e4aff8 / 0x1e4b128 / 0x1e4b1c8 / 0x1e4b220 / 0x1e4b334
  ldr w0,[x22,#0x188]; add w0,w0,#1; str w0,[x22,#0x188]
```

每处理一条被跟踪的应答就 +1，并立刻 `unregisterResponseObject`，所以只计一次。
`tick` 的 `cmp w0,#0x11; b.le ret` = “18 条全到才继续”。

**完整等待集（18 条，全部 +1）**：

```
0x2776 0x27AA 0x27DA 0x283F 0x28AC 0x28BB 0x28D3 0x296D 0x2984
0x298E 0x2A32 0x2A96 0x2AFA 0x2D52 0x3B62 0x3B67 0x3C9F 0x4012
```

注册但不分发、不 +1 的 7 条：`0x28DC 0x28E6 0x2917 0x296A 0x2B5E 0x2F46 0x2F47`。

**协议映射更正**：

- `0x28BB` = `cs_ger_info 0x28A1` 的应答（请求对象 `+0x20` 存的就是 0x28BB），
  不是 `0x28BA+1`。服务端原来一律 `+1` 回 `0x28A2`，客户端不认。
- `0x2984` = `ItemManager::sc_item_bag` 全量快照，没有对应 `cs_*`；
  `cs_item_bag 0x2969` 的 `+1` 应答 `0x296A` 是 `sc_item_new`。
- `0x3B67` = 团队战力广播，无发送方，必须服务端 push。
- `0x3B62` 不是缺失，就是 `cs_trSpecial_info 0x3B61` 的 `+1` 应答。

**已改服务端**：

- `ResponseCommandFor(0x28A1) -> 0x28BB`（frame.hpp + self-test）。
- `World::TakePushes()`：`OnItemBag` 后推 `0x2984`，`OnGerPosList` 后推 `0x3B67`
  (u64)，main.cpp 在正常应答后按序写出。
- `EnsureRoleBound` + `Repository::LoadFirstRole`：强制加载的新 socket 不发登录，
  没有角色时所有 role 应答都是 1 字节错误包；现在自动绑 DB 第一条角色。

**实测**：`+0x188` 从 0 涨到 12（修前 1~2），0x28BB/0x2984/0x3B67 都被观察到 +1。

**新卡点（客户端侧）**：

- `SocketHeartBit::cs_autoconnect @0x112c270` 会调 `clearResponseObjects @0x112ada8`，
  一次重连就把 24 个加载回调全部清空。
- 客户端并行开 8 个 recv 线程，但都从 `[SocketClient+0x20]` 读同一个 fd，
  日志成片 `error get <巨大数字>`（把 kind/cmd 当长度），流被读串。

工具：`tools/frida_loading_trace.py`（单会话安装+trace）、
`tools/frida_loading_trace2.py`（不调用登录/握手，纯安装+trace，支持 `CREATE_ARG=0/1`）、
`tools/frida_probe_loading_stage.py`（附着到已有场景读 idx）。
跨 Frida 会话的 Interceptor 会互相覆盖，`create` 必须和 trace 在同一个脚本里。

### 2026-11-03 续七十一：M5 达成——CAS 修掉 recv fd 竞态，主城渲染成功

**根因**：`SocketClient::lazyInitThreadSemphore @0x1129cbc` 是 check-then-set
竞态。20 个模块同时 `Send`，每个都看到 +4 的"已初始化"字节为 0，各自创建
connect/recv 线程；所有 recv 线程都从 `[SocketClient+0x20]` 读同一个 fd，
第一帧长度被抢走后其余线程把 kind/cmd 当长度，日志成片
`error get <巨大数字>`，18 条加载应答永远到不齐。

**客户端补丁**（`tools/patch_client_loading.py`，fix12 -> fix20）：

1. `PM_AbsolvedInterface::allowShow @0x118762c` -> 0：
   跳过空 Spine 路径的"解封入口"，避免 `spSkeleton_create(NULL)`。
2. `NSGameHelper::setRoleHeadFrame @0x11421e8` -> ret：
   动态表 82（头像框）未由加载应答填充，保留图层只跳过头像框。
3. `lazyInitThreadSemphore` 的 `ldrb/cbz` 改成代码洞穴里的
   `ldaxrb/stxrb` CAS（洞穴 0x1219078，未被任何符号覆盖）：
   只有第一个调用者创建连接，其余走原返回块 0x1129cd4。

**实测（正常服务端 + `CREATE_ARG=1` + 无注入）**：

```
error get = 0
recv #1..#20 全部按序到达（0x296A/0x28DC 不计数，18 条 +1）
idx = 18
TK_SceneMain::init loading time 0.556256
画面：货币栏、功能入口、扭蛋/商店、角色、剧情提示，进程稳定存活
```

**仍然需要 frida 安装加载场景**：`TK_LayerFirstLogin::sc_account_login
@0x1d07cdc` 调的是 `create(false)`，而 tick 的 `+0x18d==0` 分支只建
`TK_LoginNotice`；主城必须 `create(true)`。自然流程的 server list 行点击是空函数，
所以要么保留 frida 安装（`CREATE_ARG=1`），要么把 0x1d07cdc 的
`mov w0,#0` 改成 `#1` 并给 server list 加自动进入逻辑。

离线验证工具链（完整记录在 HANDOFF_M5 0.5 / 工具表）：
`frida_record_requests.py` 录请求 -> `capture_all_replies.py` 抓 218 条应答 ->
`frida_offline_full.py` 注入；`frida_offline_silent.py` 是 18 条最小注入版。
注意 `testResponse` 会自动加 u16 len，输入 SerBuffer 从 kind/cmd 开始。

### 2026-11-03 续七十二：自然流程自动进加载场景的四条尝试（均未成）

目标：不装加载场景，冷启动后自动进主城。四条客户端补丁都试过：

1. `fix21` `TK_SceneServerList::tableCellTouched` -> `create(true)+replaceScene`：
   启动时 QuickSDK 红包浮层盖屏，`go to : TK_SceneServerList` 之后场景树仍是
   `TK_SceneLoginBackground`，行点击未验证。
2. `fix22` `TK_SceneLoginBackground::scene` -> `TK_SceneLoading::scene(true)`：
   启动过早，随后登录背景/版本层又把场景盖回去。
3. `fix23` 在 `TK_SceneServerList::create` 返回前把 `TK_SceneLoading::create(true)`
   作为子节点挂上：客户端只到 `go to : TK_SceneServerList`，加载层没有 tick。
4. `fix24` 在 fix23 基础上把 `TK_SceneLoading::init` 的 `canAutoConnect>1` 分支
   改成无条件 `initData`：仍然没有加载层 tick。

5. `fix25` 把 `TK_SceneLoginBackground::enterVersionLayer @0x1e4cd10`
   直接替换成 `TK_SceneLoading::scene(true)+replaceScene`，并强制
   `TK_SceneLoading::init` 走 `initData`：客户端 170 秒仍停在登录背景，
   `enterVersionLayer` 根本没被调用——QuickSDK 的设备 ID 获取
   (`tt_fetch_did_error`) 一直在重试，版本检查没走完。

**结论**：本环境下 `TK_SceneServerList`/`TK_LayerFirstLogin` 层并没有真正加入
运行场景（`frida_dump_scene.py` 根节点始终是 `23TK_SceneLoginBackground`），
而且 SDK 登录/设备 ID 流程会长时间卡住，所以从那里挂加载层不会执行。
自然流程的下一步是先修 SDK 启动/UI 层（设备 ID、红包浮层、谁负责 addChild），
不是协议或 18 条应答。

**已验证可用的路径仍是 HANDOFF_M5 0.5**：fix20 + `CREATE_ARG=1` 的 Frida 安装，
正常服务端、零注入、`error get=0`、idx=18、`TK_SceneMain::init loading time 0.556`。

---

## 2026-11-08 ★ 顶栏金币/体力归零收口 + 体力上限改成客户端补丁

### 结论

顶栏 `金币 0 / 体力 0` 的根因是 `cs_role_info` 的帧只有 **62 个字段**，不是
2026-11-07 那轮写的 93 个（那轮按函数地址线性扫 `Read*`，把失败路径上的重复读
也算进去了，导致 7/8/9/10 之后整体后移）。沿**成功边**遍历（`cbnz w0,T` 走 T，
`cbz w0,T` 走 fall-through）再按 `.rela.dyn` addend 反查 setter 名，得到真实槽位：
`6 等级 +0x68`、`7 经验 +0x70`、`8 金币 +0x78`、`9 徽章 +0x80`、`10 钻石 +0x88`、
`15 体力 +0xc4`、`17 下一点体力绝对时间 +0xdc`、`52 首发精灵 +0x1d8`。

### `sc_role_base_config`（0x27CB）推不动

`TK_RoleData::sc_role_base_config @0x1e346f4` 会读 `{u8 体力上限, u8 探索上限}`
写 `+0x100` / `+0x102`，而 `+0x100` 就是顶栏 `体力：%hd/%d` 的分母。但：

- frida 对照：推 0x2782 时 `sc_role_update_energy @0x1e32140` **命中**，
  推 0x27CB 时 `sc_role_base_config` **不命中**（本地 `testResponse` 注入也一样）；
- 尽管 `TK_RoleData::C2 @0x1e37a4c` 确实 `registerResponseObject(0x27CB)`，
  同一个 cmd 还被 `PM_LayerHonorShop::C2 @0x16279b8` 注册，槽位争用；
- 结果 `TK_RoleData+0x100` 一直是构造时的未初始化堆，三次启动见过
  41728 / 52528 / 53104。

### 处置：`patch_client_loading.py --m10`

在 `TK_RoleData::C2` 里把 120 直接写进 `+0x100`（`bl CCObject::C2` 改道走桩：
`movz w1,#120; strh w1,[x19,#0x100]; bl CCObject::C2; b 0x1e378a0`）。
真机顶栏变成 `金币 6.00千 / 体力 120/120`，等级 5、经验条 99%。

**代价最大的坑**：桩里返回原流程必须是真 `bl`（0x94xxxxxx）。第一版用 `b_enc()`
发出的是 `b`，桩不返回 → 构造函数在 `str CCObject vtable` 之前就 `ret` →
下一个跑起来的 `PM_GalacticaManager::C2` 在 `blr x3` 上 SIGSEGV
（`pc=0x2bf1200`，零填充区）。`b_enc` 只能发纯跳转，已加 `bl_enc()`。

### 顺带真机验过

试炼窟 → 世界BOSS → `cs_nanm_fight`(0x308F) → 胜利结算窗正常渲染
（累计伤害 992/1.00百万、金币/徽章奖励位、`确定`、右下 `x2`），说明 M8 切片
10/11 的 `structDatas` mode 0 包体不会被判成 `nullptr`。

---

## 2026-11-08 ★ 返回箭头点不动：不是处理器缺失，是触摸路由

### 现象

试炼窟 / 世界BOSS 面板右上角的返回箭头点了没反应，只能用系统返回键（弹"确认退出游戏"）。

### 排除掉的可能

1. **处理器缺失**：排除。`PM_LayerProvingMain::onCloseClicked @0x17741fc` →
   `PM_FunctionManager::goFunction(301, this)`；`TK_NodeNanMan::onCloseClick
   @0x1de5464` 也存在。
2. **CCB selector 名字解析失败**：排除。hook 两个 resolver
   （`0x1774250` / `0x1de3a8c`，**selector 名在 x2，不是 x1**）打印真实名字：
   试炼窟只来了 `onDetailClicked`（→ NULL，卡片模板用）和 `onCloseClicked`
   （→ 正常解析）；世界BOSS 来了 9 个名字全部解析成功
   （`downinfoClose`/`onRuleClicked`/`onReportClicked`/`onAchivmentClick`/
   `onAutoBattleClick`/`onBattleClick`/`onRelifeClick`/`OnGetRewardClick`/
   `onAddBuffClick`），里面**没有 back/close**。

### 目前的结论

真机在「世界BOSS」标题条上竖着扫（x=870，y=200/240/280/320/360）**没有任何
CCMenuItem 被激活**；而同一点在试炼窟里曾经激活过它下面的
`PM_NodeEntranceIndexUnit`（列表行）。→ 标题条那一条没有触摸目标，点击**穿透**
到下层被吞掉，所以箭头永远收不到点击。

### 两个工具坑（比结论更值钱）

- **坐标换算**：设计分辨率 640×1223 被**非等比**拉伸到 1080×2340，
  `device_x = logical_x × 1.6875`、`device_y = y_from_top × 1.9131`。
  不是"等比 + 黑边"。之前一堆"点了没反应"是 y 算错。
- **面板不在 running scene 的子树里**：`frida_dump_scene.py` 走
  `CCDirector+0xb0` 有时能摸到 `TK_NodeNanMan`（depth=2, 640x1223），有时摸不到；
  要稳就拿实例必须 hook `PM_LayerProvingMain::C2 @0x17749e4` /
  `TK_NodeNanMan::C2 @0x1de5c44`。

### 下一步

开面板**之前**挂 C2 hook 拿实例 → 带 scale/anchor 遍历子节点 → 找画在
(1080×0.81, 2340×0.095) 附近的节点，看它是 `CCMenuItemImage` /
`CCControlButton` / 普通 sprite，rect 在哪。三种可能：rect 错位（补丁改
position）、节点根本不存在（箭头是共享 header 画的，要补触摸目标）、
被下层 `CCTableView` 盖住（缩 view size / 提触摸优先级）。

---

## 2026-11-08 ★ 环境：模拟器掉线重启后，冷启动卡在 QuickSDK 登录框

### 发生了什么

跑返回箭头那轮，`adb devices` 突然空了（qemu 进程退出），`m5_launch.sh` 卡在
`adb wait-for-device`。按 `HANDOFF_ARCHIVE_2026-10.md` §3.1 重启：

```bash
emulator -avd pkq -writable-system -no-snapshot -no-boot-anim -gpu swiftshader_indirect &
adb wait-for-device && adb root && sleep 5
adb reverse tcp:12380 tcp:12380; adb reverse tcp:11010 tcp:11010; adb reverse tcp:80 tcp:80
nohup adb shell /data/local/tmp/frida-server > /tmp/pkq_fs.log 2>&1 &
```

`frida.get_usb_device()` 能连上，reverse 三条齐了，**但冷启动连着两次 `M5 FAIL
(error get=0)`**：`am start SplashActivity` 之后画面停在 QuickSDK「用户登录」
（guest/密码已填），点「登录」无反应，`logcat` 里连 `cocos2d-x` 的日志都没有
（cocos 主循环被 LoginActivity 挡着，`CCHttpClient` 的回调也就不会派发）。

### 结论

不是协议/补丁问题，是 QuickSDK 的登录态在模拟器重装/重启后丢了，
而 `m5_launch.sh` 假设「已经登录过」——它只做
`am force-stop` + `am start SplashActivity` + 等 100s + 装加载层。

### 下次恢复顺序

1. 先确认设备侧齐了（`adb devices` / `adb reverse --list` 三条 / `frida-server`）；
2. 手动点一次 QuickSDK 登录（点「登录」）；**点不动就说明 HTTP 出不去**，
   检查 `adb reverse tcp:80` 和后端 `/guest` 有没有被打到（`/tmp/pkq_srv.log`）；
3. 登录态恢复后再跑 `bash tools/m5_launch.sh`（它会 force-stop 重来，所以
   登录这一步必须在它之前完成，或者在登录成功后直接手动装加载层：
   `CREATE_ARG=1 ~/pkq-venv/bin/python tools/frida_loading_trace2.py`）。
4. `tools/frida_forge_once.py` 这轮直接 `abort was called`（它假设脚本里那几个
   地址能直接 fire），暂时不可用——别在这上面耗时间，走第 2 步。

---

## 2026-11-08 ★ 三件事收尾：箭头能点、商店买得通、世界BOSS 数值换成表推导

### 1. 返回箭头「点不动」是坐标错，不是客户端问题

设备坐标 `(990, 247)`，试炼窟 / 世界BOSS / 商店三个面板都点得动。之前记的
`x=870` 是把 640×1223 设计分辨率换算到 1080×2340 时算错的 x。`HANDOFF_NEXT.md`
里那段「触摸路由被 CCTableView 吞掉」的推演已标注撤销（反编译记录保留）。

同轮真机验完**商店购买**：樱桃果 500 金币，顶栏 `6.00千 → 5.50千`。
限购字段也对上了：客户端 `shopGoodsCanBuy @0x1e61b60` 读
`TK_ShopGoodsItem+0x1c`（上限，`-1` = 无限）、`+0x20`（已买），服务端
`world.cpp` 的 `cs_shop_buy` 回包就是 `shop_id, goods_id, bought, limit, u8 refreshType`。

### 2. 世界BOSS：血量池和每场奖励都不再是魔法数

- **血量池**：`NanmMaxHp()` = `ScaleStat(boss.hp, boss_level) × kNanmBossHpScale`，
  `kNanmBossHpScale = 12` → boss 妙蛙种子（`general:1429`，gerHpMax 986，
  SpeedGrow 0.28）10 级 = 1695 × 12 = **20,340**；表里没有专门的 nanm boss 表
  （`themeboss_boss` 只映射 spine），所以系数留在代码里并写明理由：共享血池、
  单场约 1000 伤害 → 一季 60 分钟约 20 场。回退值 20000；赛季行 `max_hp != 0`
  时优先用库里的值。schema v12 迁移只重写旧的 1,000,000 占位。
- **每场奖励**：`kNanmGoldPerDamage = 10`，即 `伤害/10` 金币（受赛季剩余血量池
  封顶）→ 单场约 95~100 金币，整季上限 2,034 金币，叠在领奖 5,000 之上。
- **回包尾三个 u32 不再写死 500000 / 1000 / 2000**：
  `+0x64` 是「boss 已死」标志 —— `TK_NodeNanMan::onAssignCCBMemberVariable
  @0x1de3c9c` 里 `+0x218 = m_pNodeLife`、`+0x220 = m_pNodeDie`，`onResetWnd
  @0x1de88a8` 在 `+0x64 > 0` 时把 life 藏起来、die 亮出来，`onAutoBattleClick
  @0x1de7298` 也会改成只弹一句话。旧值 500000 等于对外宣布「boss 已死」，所以
  现在发 0。后两个 u32 是 `TK_SceneGame::setReward` → `PM_LayerAllResult::createHulao
  → initHulao @0x1361220` 的两个图标数量（`0x1361350 mov w0,#0x4e27` = 金币
  20007、`0x13613e8 mov w0,#0x4e26` = 徽章 20006，表见 `xml/item/item` 第 8543/8545
  行）。金币格发**实际付出去的数额**，徽章格恒 0（角色还没有徽章货币，
  `PushCurrency` 也只发 0），结算页不可能虚报。

### 3. 断言跟着改

- `vertical_slice.py` 新增 `cs_nanm_fight pays exactly what the result screen
  shows`：开打前记 `coin`，按 `1+2+2+3*62+4+1` 定位回包尾三个 u32，要求
  `shown == coin_after - coin_before`。注意 **`p_fighter` 线上是 62 字节**，
  不是客户端结构体的 0x60，用 0x60 会 `struct.error: requires a buffer of at
  least 302 bytes`。
- `persistence_check.py`：第二场之后现在会加金币，翻篇检查改成比
  `gold_reset == gold_3`（之前误报 `gold 5034 -> 5068`）。

### 4. 新工具：`tools/frida_ui_text.py`

按场景树打印所有 label 的文本 + 算好的 `tap=(x,y)`，找不到按钮时先跑它，别猜坐标。
两个坑记一下：

- `CCLabelTTF`/`CCLabelBMFont::getString` 返回的 `CCString` 里是 libc++ `std::string`，
  data 在 **+0**，但**必须逐字节读到 NUL**：`Memory.readUtf8String(48)` 会先读满
  48 字节，跨页就抛异常，表现成「所有 label 文本都是空」。
- `convertToWorldSpaceAR @0x1f2ca84` 用不了：它把 8 字节 `CCPoint` 放在
  **s0/s1**（浮点聚合）返回，x0 里没有可用值；Frida 也不接受把它的返回值塞进
  `DataView.setBigUint64`（`cannot convert to bigint`）。改成沿父链累加
  `getPositionX/Y @0x1f2b46c/0x1f2b474` 得到近似世界坐标——够用来点按钮，
  但地图层有平移，主城那些建筑 label 算出来会偏。

## 世界 BOSS 面板「累计伤害:0」修复（真机验证通过）

上一轮在真机上看到血量条是 `992/20.34千`，但下面那行「累计伤害」永远是 0。根因和
修法如下，全部用 frida 在设备上确认过。

### 1. 两个字段、两种渲染时机

- **HP 条**（`%lld/%lld`，左 = 已掉血量，右 = 血量池）由
  `TK_NodeNanMan::sc_nanm_hp_sync @0x1de6ac0` 实时重画，读 `data+0x50` / `+0x40`。
- **累计伤害**在 `TK_NodeNanMan::onResetWnd @0x1de7fa0` 里只画一次：
  `0x1de85e0 ldr x1,[x0,#0x58]` → `NSGameHelper::FormatNumber @0x114012c` →
  `sprintf("累计伤害:%s", …)`（字面量在 va `0x23fc1f8`）。之后没有任何路径会重画它。
- 写这两个字段的只有 `TK_EventManager::sc_nanm_init_state @0x1c6967c`（cmd
  **0x3073**）：`u64→+0x50`、`u64→+0x58`、`u32→+0x60`、`u32→+0x64`。数据对象就是
  `[manager+0x18] objectAtIndex:2`，和面板 `+0x298` 指向同一个。

### 2. 顺序实测（`tools/frida_nanm_hooks.py` 新加的 hook）

点开面板时客户端自己发 `cs_nanm_open`，服务端回包后依次推 `0x3073` / `0x3084`，
frida 打出来的时间戳是：

```
[48.927] TK_EventManager::sc_nanm_open
[48.933] TK_EventManager::sc_nanm_init_state buf=0x…
[48.934] TK_EventManager::sc_nanm_hp_sync  buf=0x…
[48.993] TK_NodeNanMan::onResetWnd self=0x… state=2 boss=5020 hp=20340
```

也就是说节点是**在这几帧之后 ~40ms** 才建的，所以「跟回包一起推」就足够，
不需要登录时提前推（登录时推会被 `World::OnLogin` 后面紧接的测试帧当成回包，
`vertical_slice` 的严格配对会直接报 `0x3073 != 0x27da`，这条路已经放弃）。

### 3. 改了什么

- `World::NanmTakenDamage()`：赛季血池已掉血量 = `Σ nanm_ranks_[].damage`，
  按 `NanmMaxHp()` 封顶；`World::PushNanmDamageState()` 用它填 `+0x50`，
  用「自己这一行」的 damage 填 `+0x58`，再补一帧 `0x3084`。
- `OnNanmOpen` 原来是把**自己的** damage 写进 `0x3084`（HP 条），等于把全服血池
  当成个人伤害；现在 `0x3084` 发血池值，个人值走 `0x3073` 的第二个 u64。
- `vertical_slice.py`：`0x3073/0x3084/0x308B` 登记为无请求的推送帧；
  `面板 damage` 改从 `0x3073` 的第二个 u64 读（`own_damage()`），
  并断言 `taken >= own`（血池是合服口径，单人板上两者相等）。

### 4. 真机回归（1080×2340，emulator-5554）

冷启动（`m5_launch.sh` 100s + `frida_forge_direct.py --uid vsh11106` +
`am start …ProjectK` + `CREATE_ARG=1 frida_loading_trace2.py`，本机
`TK_SceneMain::init loading time 1.238518`）→ 跳引导 `(181,230)` → 试炼
`(800,2090)` → 世界BOSS `(539,445)` → 挑战 `(540,1729)` → 结算 确定 `(542,1582)`：

- 结算页：造成伤害 **992**，奖励 金币 **99**；库 `role.gold 5599 → 5698`，
  `world_boss.damage = 992`。
- 回到面板：`992/20.34千`、`累计伤害:992 4.87%`（992/20340 = 4.877%，
  战报窗写 4.88%，四舍五入口径差一格）。
- 关掉面板再开一次（不打架）：仍然是 `992/20.34千` + `累计伤害:992 4.87%`，
  说明 `+0x58` 是随 `cs_nanm_open` 的回包一起到的，不是打完才补上。
- 中途发现服务启动日志里有 `[world] world-boss season ended, board reset`：
  上一季的 `end_time` 已过，赛季翻篇后血池归零，所以第一次进面板看到的
  `0/20.34千`、`累计伤害:0` 是**正确**的，不是同一个 bug。

### 5. 还没做

- 结算页「我方伤害排名」那一行仍是 `妙蛙种子 0（0%）`：`p_fighter` 里的
  `harm` 字段还发 0，需要按 `initHulao` 读的那个字段把单场伤害填进去。
- 面板顶部「全体加攻 +0%」同理，要 `0x3076`（buff）帧。

## 「我方伤害排名: 妙蛙种子 0（0%）」——`p_fighter+0x48` 不是伤害

想给结算页那一行填数字，先把 `harm` 填成了单场伤害，结果**客户端直接 abort**：

```
F libc: Fatal signal 6 (SIGABRT) in tid (GLThread 51)
#04 __cxa_throw
#08 TK_GerManager::getGerRealNameWithType(char*, u16, short, int)+372
#09 TK_NodeShow::init(p_fighter*, int, CCNode*, bool)+1104
#11 TK_SceneGame::loadArmy()+792  ← 收 sc_nanm_fight 建战斗场景时崩
```

反编译对上了：`TK_NodeShow::init @0x1df74f4` 把 `[fighter+0x48]` 取出来，和
`[+0x38]`(属性)、`[+0x8]`(type) 一起传给

```
0x1df7668  bl NSGameHelper::setGerEffect @0x1143fa8      (u16 type, u8 attr, int value)
0x1df7680  bl NSGameHelper::setBgGerEffect @0x1144170
```

也就是说 **`+0x48 = 精灵特效 id`**，不是累计伤害。填 992 等于让它去查一个不存在的
特效，内部 `std::string` 长度炸掉 → 未捕获异常 → SIGABRT。同理 `+0x4c` 也是特效相关。

所以 `harm` 恢复成 0，并在 `src/world.cpp` 里把这段写死成注释，避免下一轮又试一次。
结算页那一行的数字来自**动作流**（`onMainOver` 按 action 累加），我们发的
`actionCount = 0`，所以它只能显示 `0（0%）`——这与「战斗过程还是假的」是同一件事，
要做真数字就得先编 action 流。

顺带确认：`p_fighter` 里能安全使用的只有 `uid/type/slot/hp/max_hp/attack/speed/
pos/camp`，`+0x48/+0x4c` 是特效、`+0x50` 起的 `extra` 也没验证过，别碰。

### 5.1 回归（`e6a1c3c` 之后，真机）

同一套冷启动流程再打一场（本次赛季已翻篇：面板倒计时从 00:49:18 起算，
库 `world_boss.damage` 从 1984 重置后重新记 992）：

- 结算页：**胜利** / `造成伤害 992` / 金币格子 `99`；库 `role.gold 5797 → 5896`。
- 回到面板：`992/20.34千`、`累计伤害:992 4.87%`、`当前排名:1`，血条红色填充约 5%。
- `adb shell pidof net.crimoon.pm.quickgame` 前后都是 10469，**没有再 abort**；
  `logcat -b crash` 无新记录。
- 「我方伤害排名」仍是 `妙蛙种子 0（0%）`：`actionCount = 0`，动作流没发，
  这一行没有数据源，属于已知限制而不是回归。

## 2026-11-09 ★ 副本流程走不通：客户端里「冒险」是个死按钮；道馆只差 info

这一轮的目标是「按 §5.2 把没跑过的流程（副本/星级宝箱/章节宝箱/扫荡/道馆）跑一遍」。
结果是：**前四项在本客户端里没有入口**，道馆面板能开但卡片点不动。顺带把
`tools/frida_ui_text.py` 的坐标修到逐像素可用（`8240f66`）。

### 1. 找入口的三条弯路（别再走）

- 底栏中间那个大圆按钮**不是**副本：它是**新手引导**画出来的指针环。引导在
  第 2 步（`tutorial.xml` id=2「pos 指向【冒险】按钮」），点它只发
  `cs_role_log_guide_state(1)`，`TK_TutorialManager` 的 `curTypeID` 不动
  （字段：`curTypeID+0x1c`、`statusID+0x20`、`skip+0x2c`；刚登录是 2/1/0，
  点完「跳过引导」变 189/189/1）。
- 直接调 `PM_FunctionManager::goFunction(type, nullptr)` 只能用来**探测**：
  `getInstance @0x12b5370`、`goFunction @0x12b6558`。303 直接 `abort was called`，
  723 不 abort（但也不开面板，它需要 entry 的 data source）。
- 试炼窟里的卡片按等级锁：`挑战/无尽深渊/次元空间` 20 级、`史诗副本` 30 级、
  `修行之地` 55、`符文争夺` 60、`消消乐` 65；道馆和世界BOSS 不锁。
  把角色拉到 12 级后底栏**没有**多出任何按钮，所以等级不是副本的卡点。

### 2. 「冒险」= function type 303，绑在一个空节点上

```
PM_LayerCommand::initFunctions @0x13fe9f0
   +0x1c0 -> bindEntry2Target(301) 主页   95,2119
   +0x1c8 -> bindEntry2Target(108) 背包   282,2119
   +0x1d0 -> bindEntry2Target(306) 队形   96,2119
   +0x1d8 -> bindEntry2Target(303) 冒险   540,2119   ← 副本，空节点
   +0x1e0 -> bindEntry2Target(724) 赛场   984,2119
   +0x1e8 -> bindEntry2Target(723) 试炼窟 798,2119
```

`+0x1d8` 那个节点：`CCNode`、size 0、无子节点、无贴图。frida 直接 dump
（`tools/frida_ui_text.py --nodes` 看不到它，因为它没有 PM_/TK_ 类名，得用
`/tmp/dbg_cmd2.py` 那种「先取 PM_LayerCommand，再读成员」的写法）。

点它的现场：服务端零包、`adb logcat` 零输出、面板零变化。而 `xml/functions` 的
page「下放功能按钮」里 type 303 的 `enable/select/disable/activateccbi`
**四个属性全是空串**——贴图和 CCB 都没配，所以它本来就没东西可画、也没监听器。

补充：type 303 在 `getFunctionType()` 里对应**两个**类
（`PM_AbsolvedInterface` 和 `PM_CampaignInterface`），后者是 `cs_xbattle_*`
那套挂机战役。APK 里 `unzip -l rxjlw_971_quickgame.apk | grep -i absolved` 为 0，
即 `PM_AbsolvedEntranceWnd` / `PM_LayerAbsolvedIland` 的 ccbi 根本没打包；
`gui_main_chapter*.ccbi` 属于 `PM_ChapterInterface`（章节详情页，得先有
iland 才能进去）。

⇒ M8 的「副本 / 星级宝箱 / 章节宝箱 / 扫荡」在这台客户端上无法真机验收，
协议级断言（`vertical_slice.py` 4–13 段）就是现有最高证据。要真机继续只有两条路：
接 `cs_xbattle_*`（campaign），或者改客户端补一个入口（风险高，不推荐）。

### 3. 道馆（813）能开，卡片点不动

真机：主城 `试炼 (798,2119)` → 试炼窟第二张卡「道馆」`(540,750)` →
`PM_LayerDojangMain` 打开：`剩余扫荡次数:0` + 8 张卡（枯叶/彩虹/红莲/华蓝/
尼比/常磐/金黄/桔梗）+ 右上返回 `(990,240)`。服务端收到 `cs_battle_dojang_info`
（0x27F5）。点卡片：零包、零变化。

`PM_DojangManager::sc_battle_dojang_info @0x1262bc8` 的真实布局：

```
u32  -> +0x1c  setFightTimes      (面板「剩余扫荡次数:%d」@0x1465b70 读它)
u32  -> +0x24  setAlreadyBuyTimes
u16 n ; n x { u8 chapterId, u8 state }   -> std::map<int,int>（getChapterState）
u32  -> +0x20  setCanBuyTimes
u32  -> +0x2c  setOpenLayer（非 0 时后面还有一块，未解）
```

`PM_NodeDojangUnit::onResetWnd @0x1992584` 对 `getChapterState(chapter)` 按
`1/2/3` 分支（其余走未解锁），所以章节表为空时卡片必然不可点。
`PM_LayerDojangMain::onResetWnd @0x1465ad4` **只跑一次**（面板创建时），info 必须
在同一个回包里带上章节状态，晚一帧不会再重画。

现状：`src/generated_handlers.cpp` 里 dojang 四个命令还是 16 字节零填充的 stub，
所以 UI 停在「能开、点不动」。下一刀 = 按上表实现 info（`fightTimes` 取每日 3 次），
再补 `fight`(0x27F7) / `harvest`(0x27F9) / `buy`(0x27FB)。

### 4. `frida_ui_text.py`：坐标两个 bug，都修了

- `world()` 只累加 `position`，忽略 `scale` 与 `anchorInPoints`。反编译
  `CCNode::nodeToParentTransform @0x1f2a148` 得到真公式
  `(p - anchor)*scale + position (+ anchor if ignoreAnchorPointForPosition)`；
  主城每个全屏 `CCLayer` 都是 `anchor=(320,611)` + `ignoreAnchor=1`，所以顶栏坐标
  全体跑飞。`convertToWorldSpace @0x1f2c99c` 只做 node→parent，不能直接用。
- 逻辑→设备映射错在顶部：`CCEGLViewProtocol` 的 frame 是 **1080x2063**（不是
  1080x2340），design 640x1222.5，`scaleX=scaleY=1.6875`（+0x64/+0x68），
  窗口原点 `(0,145)`（`dumpsys window` 里状态栏高度）。旧公式
  `(1223 - y)*1.9131` 在屏幕底部几乎对、到顶栏差 ~110 px。
  现在 `frameH/scale` 从客户端读、`win_y` 从 adb 读，末行打印
  `view={...} window=(0,145)`。

逐像素核对（1080x2340 截图，量的是文字中心）：
顶栏 `5.89千 (363,360)/(实测 357)`、`120/120 (996,360)`、`vsh11106 (309,247)/(242)`、
`99% (1026,298)/(297)`；底栏 `队伍 (94,2119)/(90)`、`背包 (282,2119)/(262，含图标偏移)`、
`试炼 (798,2119)/(798)`、`竞技场 (984,2119)/(985)`。`--nodes` 新加的类名过滤就是靠这一项
找到 `PM_NodeProvingEntry` 等底栏节点的。

### 5. 顺带发现的服务端缺口

`cs_role_get_guide_state`（0x27A9）恒回 `u16 0`，所以每次登录客户端都把新手引导
从第 1 步重放（每次冷启动都会弹「新的冒险开启了…」）。要收掉得先定义
「189 = 已跳过」之类的语义并落库。

---

## 2026-11-09 ★ M11 切片 1：道馆卡片能点了（`cs_battle_dojang_info`）

用户二选一里选了「道馆」。这一轮只做 info（`M11_DOJANG.md` 有完整规格），但它把
上一轮卡住的两件事一起解决了：面板数值、卡片可点。

### 1. 为什么卡片点不动——两个错误叠加

`cs_battle_dojang_info` 的 stub 回的是 16 字节零填充，而
`PM_NodeDojangUnit::onResetWnd @0x1992584` 对 `getChapterState(chapter)` 只认
1/2/3 三个分支：查不到时 `PM_DojangManager::getChapterState @0x1262754` 会**插入 0**，
0 走 default 分支 —— 精灵卡和馆长 spine 显示，`m_pNodeLocked`/`m_pNodeUnPassed`/
`m_pNodePassed` 全部 `setVisible(0)`，而 `挑战`/`扫荡` 两个 CCControl 就在后两个节点
里，于是点击被吞、服务端零包。

成员名→偏移是这一轮新解的（`onAssignCCBMemberVariable @0x19917c4` 的 strcmp 表）：
`m_pNodeTrainer+0x1d0`、`m_pNodeGer+0x1d8`、`m_pNodeLocked+0x1e0`、
`m_pNodeUnPassed+0x1e8`、`m_pNodePassed+0x1f0`、`m_pNodeItem1/2+0x1f8/0x200`、
`m_pNodeReward+0x208`、`m_pGerCard+0x210`、`m_pSpriteBG+0x218`、
`m_pTTFLockDesc+0x220`、`m_pTTFName+0x228`、`cellsize+0x1c8`。所以
state 1 会把 `lockdesc` 写进 `m_pTTFLockDesc`：那张「通关普通副本第20章解锁」
就是这条路径画出来的。

### 2. 两条旧结论被推翻

- **「`PM_LayerDojangMain::onResetWnd` 只跑一次、info 必须同一帧到达」是错的。**
  `PM_LayerDojangMain::onServerMsgRecv @0x1465cc0` 收到 0x27F6 就调自己的
  `onResetWnd`，面板会整片重画；只跑一次的是 `剩余扫荡次数` 那一行
  （只在 0x27FA/0x27FC 时刷）。入口顺序也印证：`onEntryClicked @0x1260e70`
  是「先 createFunctionDialog() 建面板 → 再发 `cs_battle_dojang_info`」。
- **info 回包没有第五块。** 旧文档写「`u32 → +0x2c`（openLayer），非 0 时后面还有
  一块」。真机反编译看 `0x1262d54` 读的是**客户端自己的成员** `+0x2c`：非 0 时由
  handler 自己 `PM_LayerDojangMain::create()` + `replaceMainSceneSubLayer`（另一条
  入口的分支），和回包无关。`protocol.yaml` 的 6 个字段正好是
  `U32 剩余扫荡次数 / U32 已买 / U16 n / (U8,U8)×n / U32 可买`。

### 3. `protocol.yaml` 的请求体类型也错了一个

`cs_battle_dojang_fight`(0x27F7)、`_harvest`(0x27F9) 写的 `['int']`，实际客户端
`WriteUINT8`（`@0x1261508` / `@0x12615e8`），只有 `_buy`(0x27FB) 是 `WriteUINT32`
（`@0x12617e8`）。真机日志 `cmd=0x27f7 in=1B` 直接证实：解析成 u32 会读到 0，于是
「点挑战服务端拿到 chapterId=0」——下一刀必须先按 u8 解析。

### 4. 门槛：用 `unlockchapterid`，不用 `lockdesc` 文案

`xml/dojangchapter` 根元素 `unlockchapterid="1006"`（普通第6章）是唯一机器可读的
门槛，客户端 `initTemplate @0x1261fcc` 也会把它读进 `PM_DojangManager+0x30`
（虽然没人用）。每行的 `lockdesc`（第15/20/25/30/40/55/70/80/90/100 章）只是
锁住时的显示文案，没有数值列，而且和 1006 互相矛盾（功能第6章开、第一座第15章开）。
本轮先按 1006 做「功能门槛 + 链式解锁」，并把矛盾点记在 `M11_DOJANG.md` §4。

### 5. 真机验收（1080×2340）

- 试炼窟卡片：`剩余次数: 3/3` + 红点（旧为 `0/3`）——`PM_NodeDojangEntry` 读的是
  `+0x1c` 和 `+0x38`。
- 道馆面板：`剩余扫荡次数:3`；枯叶道馆显示馆长 + 精灵卡 + 两个奖励图标 +
  `挑战`；彩虹/红莲/华蓝/尼比/常磐/金黄/桔梗 显示各自的 `lockdesc` 和锁图标。
- 点 `挑战`（设备 `(439,711)`）：服务端 `[cs_battle_dojang_fight] 0` +
  `cmd=0x27f7 in=1B`，别无反应（stub status=0 没有分支）——**点击不再被吞**，
  这就是切片 1 的判据。

### 6. 顺带

- `tools/seed_chapter_progress.py`：把「已通关到第 N 章」写进 `dungeon_clear`
  （和 `cs_battle_challenge` 同表同列，三颗星），用来打开被章节进度卡住的面板。
  真机用的是 `--through 1006`，27 个副本、`highest_stage` 提到 6；
  整库备份在 `/tmp/pkq-db-before-dojang.db`。
- 客户端补丁/服务端都不用改：本次全部是协议与表驱动。

---

## 2026-11-09 ★ M11 切片 2：道馆能打了（`cs_battle_dojang_fight`），顺带修掉结算包体的崩溃

这一轮把「挑战 → 战斗 → 胜利/奖励 → 下一章解锁」真机跑通了，但也第一次让
`structDatas` 那条“空动作流”包体真正进了客户端 —— 它**会崩**。

### 1. 第一次点「挑战」把客户端打回桌面

```
F DEBUG: backtrace:
 #00 pc 0000000001e43498 libgame.so (TK_SceneGame::loadArmy()+468)
 #01 pc 0000000001e44528 libgame.so (TK_SceneGame::init(sc_fight*, bool)+800)
 #03 pc 0000000001e464a0 libgame.so (TK_SceneGame::create(sc_fight*)+44)
 #04 pc 0000000001262a98 libgame.so (PM_DojangManager::sc_battle_dojang_fight(SerBuffer*)+508)
```

原因：`TK_SceneGame::loadArmy @0x1e432c4` 先 `ldr x0,[scene+0x4360]`（就是
`TK_SceneGame::init` 存进去的 `sc_fight*`），再 `ldr x21,[x0]`（`sc_fight+0` =
战数数组）→ `ldrh w19,[x21,#8]`（兵数）。我们的包体是
`u16 0 + u32 动作数 0 + u8 win`，`sc_fight+0` 是空指针 → `+468` 处 SIGSEGV。

**这条对整个项目都成立**：`cs_battle_challenge`（副本结算）一直发的是同一个空列表，
只是副本界面在本客户端不可达，一直没人点过。世界BOSS 那条（`cs_nanm_fight`）发
3 个单位所以没崩——`world.cpp` 里那段 `p_fighter` 注释就是 M6 的结论，这次把
`write_unit` 提成 `WriteFighter` / `WriteStructDatas`，副本和道馆共用。

### 2. 请求体与回包（实测）

- `cs_battle_dojang_fight` 0x27F7 的 body 是 **1 字节**（`u8 章节`），
  `cs_battle_dojang_harvest` 0x27F9 也是；只有 `_buy` 0x27FB 是 `u32`。
  真机日志 `cmd=0x27f7 in=1B`、服务端日志 `[cs_battle_dojang_fight] 0`（按 u32 读
  读到 0）都是证据。
- 回包 0x27F8 = `u8 status(1)` + `u8 章节` + `u8 状态` + `u16 1` + `PM_RewardInfo`
  + `u16 1` + `structDatas` + `u16 0`。`PM_RewardInfo::Read @0x11e9adc` 没有前导
  u16（5×u32 直接开始），所以那两个 `u16 1` 是独立开关；第三个 `u16` 非 0 会走
  `PM_LayerDoubleBattle`（2v2）。
- 状态字节直接写 `state`：赢 = 3（卡片变 `扫荡`）、输 = 2。

### 3. 敌人从哪来：`gerImage` 反查 `general`

`xml/dojangchapter` 没有敌人数值列，每行只有馆长的图。但 `general` 表里
`gercard/gercard2/3/4/gerchangecard*` 用的就是同一个 `car_ger_*.pvr.ccz` 命名：

```
第1章 gerImage=car_ger_17183  → general 7200 大翼黑龙（7星, atk 1156, hp 10380）
第2章 gerImage=car_ger_17133  → general 7130 暴走皮神
```

所以 `Catalog` 里建了一张「图名 → type id」的索引（`FindGerByCardImage`），道馆
直接用这张图对应的精灵当馆长。数值上按玩家出战精灵的等级出场、攻防各留 1/8
（`kDojangBossWeakening`）：不给弱化的话 7 星精灵对刚进道馆的号是必输的。
真机第 2 章：`boss=7130 lv=6 win=1 rounds=3`。

### 4. 真机验收

- 点 `挑战`(439,711)：进战斗场景 → **胜利** 页 → `我方伤害排名 妙蛙种子 0（0%）`
  （动作流还是空的，与世界BOSS 同一个缺口）+ `获得奖励: 暴走皮神石碎片 雷系键石碎片`
  + `确定`。
- 点 `确定`(538,1547)：回道馆面板，被挑战那张卡变成 `扫荡`；`返回(990,247)` →
  再进道馆，下一章（红莲）变成 `挑战`。**面板只在收到 0x27F6 时整片重画**，
  打完一场后其余卡要重开面板才刷新（客户端行为，不是 bug）。
- 库：`dojang_clear` 两行 `(1,1) (1,2)`，背包里有 `7804/7230/7805/7270` 各 1。

### 5. 断言

- `vertical_slice` 6d：新角色 `cs_battle_dojang_fight(1)` 回 status 2（未解锁不
  发包），解析器按真实布局读回包（现在共 112 条）。
- `persistence_check` 阶段 11：打完第 1 章的四段断言（结算内容、战斗单位
  slot `1/0xFF/0xFF` + 尾部 0 字节、碎片进背包、重打被拒、`(1,3)/(2,2)`、
  SIGKILL 后不变），现在共 61 条。

### 6. 顺带修掉副本结算的同一个崩溃

`cs_battle_challenge` 的 status 1 分支一直发 `u16 0 + u32 0 + u8 win`，也就是同一个
空战斗列表。副本界面在本客户端不可达（§5.2.3），所以它从没被真机点过、也就没暴露
——但任何人接 campaign 或补入口都会第一次就崩。本轮把它也换成
`WriteStructDatas`（3 个单位、动作流仍为空），`vertical_slice` 的 `challenge()`
同步改成解析兵表；世界BOSS 那条路径重构成同一个 helper 后**真机复验过**
（`造成伤害: 992`、`金币 ×99`，和重构前一致）。

## 2026-11-09 —— M11 切片 3：道馆扫荡（`b216cb7`）

### 1. 先反编译，再相信 `protocol.yaml`

`protocol.yaml` 把 `cs_battle_dojang_harvest` 写成 `['int']`。反编译
`PM_DojangManager::cs_battle_dojang_harvest @0x12615e8`：`WriteBegin` → `WriteUINT8(0)`
→ `WriteUINT16(0x27F9)` → **`WriteUINT8(chapterId)`**，即请求体 1 字节（和 fight 一样）。
按 int 读会把第 2–4 字节当成 id，章节恒为 0。真机日志的 `0x27f9 in=1B` 是佐证。

### 2. 回包布局：`u16` 是被丢弃的，不是数组长度

`PM_DojangManager::sc_battle_dojang_harvest @0x12616c8`：

```
0x12616f4  ReadUINT8(&status)       ; 只有 ==1 继续
0x1261728  ldr w2,[x21,#0x1c]       ; 客户端自己的剩余扫荡次数
0x1261734  sub w2,w2,#1 / str      ; 先自己减 1（服务端必须同步减）
0x126173c  ReadUINT16(&sp+0x36)     ; ← 此后再也没有引用
0x1261744  TK_RewardData::create(in); convert2TemplateValueArray;
           count? TK_LayerRewardMore::create(...) : 什么也不弹
```

所以 status 1 的包体 = `u8 1` + `u16`（占位）+ **一个** `TK_RewardData` 块。
`TK_RewardData::init @0x1e2c97c` 逐字段读：5×`u32`（coin/roleExp/gerExp/gold/
reputation）、`u16` 道具数 + 每行 `{u16 id,u16 level,u8 rank,u16 count}`、`u16`
精灵数 + 每行 `{u16 type,u16 level,u16 star}`——和 `WriteRewardInfo` 完全一致，
所以直接复用它（邮件/战斗/扫荡同一份序列化）。

### 3. 为什么只能扫已通关的章节

`扫荡` 按钮在 `PM_NodeDojangUnit::onResetWnd @0x1992584` 的 state 3 分支
（`m_pNodePassed`）上；state 2 是 `m_pNodeUnPassed`（挑战）。真机上第 1、2 章
卡片是 `扫荡`，第 3 章是 `挑战`。服务端因此要求 `DojangChapterState == 3`，
否则回 status 2（客户端没有文案，直接 return）。额度用完同理。

### 4. `dojang_daily`（schema v14）

`Role` 里一个 `DojangDaily{day, sweeps_used, bought}`，落库一张按角色的表；
`day` 用 `LocalDay()` 的本地 `YYYYMMDD`（和 `dungeon_attempt` 同一套规则）：
读的时候 `day != today` 就当 0，所以跨天自动回满，不需要定时任务、也不需要
登录时重置。`剩余扫荡次数 = 3 + bought - used`，`今日可买 = 3 - bought`。
`bought` 这一列现在就建好，切片 4（`cs_battle_dojang_buy` 0x27FB）不需要再迁移。

`kSchemaVersion` 从 13 提到 14：忘了这一步的第一个症状是重启后
`[db] schema version 14 is newer than this binary (13)` + 服务端起不来
（persistence_check 阶段 2 直接超时）——迁移步骤本身会跑，是版本闸门先拒。

### 5. 断言

- `vertical_slice` 6e（现在 113 条）：新角色扫未通关的第 1 章回 status 2，
  `剩余扫荡次数` 不变。
- `persistence_check` 阶段 12（现在十二阶段 67 条）：未通关的第 2 章回 2；
  扫第 1 章回 `status=1 / flag=1 / 7804+7230 各 1 / gers 空 / 尾部 0 字节`，
  面板计数 3→2、背包 +1/+1；再扫两次后第四次回 2 且计数停 0；SIGKILL 后计数 0、
  背包 +3/+3；把 `dojang_daily.day` 改成 `20000101` 重启 → 计数回 3。
- 真机**还没点过** `扫荡`（旧 stub 的 `u8 0` 什么都不做）。验收要冷启动客户端
  并重启 12381（换新二进制，库会 v13→v14 原地迁移）。

### 6. 真机验收（同日，类型是 `u8`/回包 41 字节都被坐实）

冷启动（`bash tools/m5_launch.sh`，先 pkill 12381 换新二进制，库 v13→v14）后：

- 试炼窟卡片 `剩余次数: 3/3` → 道馆面板 `剩余扫荡次数: 3`；枯叶/彩虹两张卡是
  `扫荡`，红莲是 `挑战`（和切片 2 末态一致）。
- 点枯叶的 `扫荡`(426,725)：服务端日志
  `[net] session 1 cmd=0x27f9 in=1B -> out=41B` +
  `[world] dojang harvest role=1 chapter=1 sweeps=1/3 items=2`。
  **`in=1B` 再次证明请求体是 u8**；`out=41B` 与布局相合（`u8 status` + `u16` +
  5×`u32` + `u16` 1 + 两行 7B 道具 + `u16` 0 = 1+2+20+2+14+2 = 41）。
- 面板头部**当场**从 `3` 变成 `2`（客户端 `+0x1c` 自减），并弹出
  「恭喜主人获得 / 大翼黑龙石碎片*1 / 炎系键石碎片*1」——`TK_LayerRewardMore`
  拿到了非空 CCArray，说明 `p_reward` 的两行道具被正确读出。
- 库：`dojang_daily = (1, 20261109, 1, 0)`、`item` 的 `7804/7230` 各 1→2、
  `user_version = 14`。
- 返回 `(990,247)` → 再进道馆（重新发 0x27f5，回包 46B）面板仍是 `2`：服务端
  发的就是这个数，不是客户端残留。

备份：动手前整库在 `/tmp/pkq-db-before-dojang-harvest.db`。客户端现在停在道馆面板，
会话是活的；要验 `buy` 不用冷启动，但**改服务端后必须 pkill 12381 + 冷启动**。

## 2026-11-09 —— M11 切片 4：道馆买次数（`00c0372`）

### 1. 请求体是 `u32 次数`，不是价格

`PM_DojangManager::cs_battle_dojang_buy @0x12617e8` → `WriteUINT32(w1)`，命令
0x27FB；唯一的调用点是 `PM_LayerDojangMain::onConfirmBuy @0x14658b8`：

```
14658b8  onConfirmBuy(int n)
  ...  getInstance()
  b  0x12617e8                 ; tail-call cs_battle_dojang_buy(n)
```

而 `n` 来自买次数对话框的回调（`PM_LayerBuyChance::setBuyCallBack`），所以它就是
「买几次」。回包 `sc_battle_dojang_buy @0x12618b4`：

```
ReadUINT8(&status)
status == 1: ReadUINT32(+0x1c)  ; 剩余扫荡次数
             ReadUINT32(+0x24)  ; 今日已买
             ReadUINT32(+0x20)  ; 今日可买
             文本 21000073（成功）
status == 2: 文本 10000127（钻石不足）
其它:        直接 return（无文案）
```

真机 `0x27fb in=4B -> out=13B`：4 字节请求、1+4×3 = 13 字节回包，完全对上。

### 2. 价格表在 `xml/allbuy`，不在 `PM_DojangManager`

`PM_LayerDojangMain::onBuyChance @0x1465bdc` 的流程是：
`PM_LayerBuyChance::create()`（全局通用「买次数」层）→
`setData(1, getAlreadyBuyTimes(), getCanBuyTimes())` → 推层。
这里的 **1 是 `xml/allbuy` 的行 id**，不是金币/钻石。`PM_BuyChanceManager::
initTemplate @0x11f146c` 读的就是 `xml/allbuy.xml`（字符串在 `0x23766a0`）：

```
<Buy id="1" costType="20008" costArray="200,400,600" /> <!--道馆次数-->
```

`getCost @0x11f0fac` = `costArray[index]`，index 是**今日已买次数**，
下标越界取最后一项；`costType` 20008 = 钻石（`xml/item/item`，和项目里
`kDiamondItemId` 同一个 id）。所以一天三次是 200 / 400 / 600 钻石。
`PM_DojangManager::setBuyCost/getBuyCost` 在整条链路里没有被调用，
旧文档「价格由服务端下发」是**错的**——现在服务端按表算，改价改表即可。

对话框的「今日还可购买 N 次」也直接读 info 的 `今日可买次数`；真机上第二次开框
看到 `消耗 400` + `今日还可购买 2 次`，说明服务端回的 `bought` 和客户端的价格
下标是同一个数。

### 3. 服务端规则

`World::OnDojangBuy`：功能未开 / 参数越界 / 当天额度用完 → status 0（客户端
`sc_battle_dojang_buy` 对 0 没有分支，静默）；钻石不足 → status 2（客户端弹
`10000127`）；成功 → 扣钻石 + `Role::RecordDojangBuy`（`dojang_daily.bought`，
`day` 变了先归零）→ 同一个 `SaveRole` 事务 → 回三个计数 + `PushCurrency`。
`剩余扫荡次数 = 3 + 今日已买 − 今日已用`，所以买一次就从 2 变 3（真机）。

### 4. 断言与真机

- `vertical_slice` 6f（现在 114 条）：功能未开的角色买次数回 status 0，计数和
  钻石都不动。
- `persistence_check` 阶段 13（现在十三阶段 74 条）：钻石 10000 → 买 1 次
  （-200、`(4,1,2)`）→ 压到 100 买不动（status 2）→ 补回 10000 买 2 次
  （-1000，`(6,3,0)`）→ 第 4 次 status 0 不扣款 → SIGKILL 后仍 `(6,3,0)` →
  `dojang_daily.day` 改成旧日期 → `(3,0,3)`。
- 真机（先 pkill 12381 换新二进制 + `m5_launch.sh` 冷启动，钻石用 SQL 垫到 10000，
  整库备份 `/tmp/pkq-db-before-dojang-buy.db`）：道馆面板 `剩余 2` → 点 `+` →
  「请选择购买次数 / 1 / 消耗 [钻石] 200 / 今日还可购买 3 次」→ `购买` →
  面板 `剩余 3`、顶栏钻石 `10000→9800`、日志 `dojang buy ... cost=200 bought=1
  sweeps=3` + `0x277d/0x277f` 推送；再点 `+` → `消耗 400` + `今日还可购买 2 次`
  → 购买 → `剩余 4`、钻石 9400、库 `dojang_daily.bought=2`。

## 2026-11-09 —— M12 切片 1：引导状态持久化（`f5af11e`）

### 1. 为什么每次冷启动都在放「新的冒险开启了…」

`cs_role_get_guide_state`（0x27A9）之前走的是 `gen_stubs` 的零回包：`u16 0`。
客户端 `sc_role_get_guide_state @0x1e89a38` 只读**一个** `u16`（没有 status 字节），
把它写进 `TK_TutorialManager+0x28`，然后 `initData @0x1e89578` 用它决定从哪一步
继续——0 就是从第 1 步。于是每次冷启动都要手点「点击继续 / 跳过引导」。

`protocol.yaml`/stub 生成器把 0x27A9 的回包猜成 `u16` 是对的，但没人给它真值。

### 2. 客户端会主动报状态，服务端只要存

- `cs_role_log_guide_state`（0x2798）：`WriteUINT16(state)`，**请求期望 cmd = 0**，
  即客户端不等回包。真机日志（本轮新二进制）在跳过时打出了三次：
  `0x2798 = 1`（点继续）→ `0x27AB = 36`（阶段推进）→ `0x2798 = 189`（跳过）。
- `cs_role_set_guide_state`（0x27AB）：`WriteUINT16(state)`，回包 0x27AC =
  `u8 status`；`sc_role_set_guide_state @0x1e858c8` 只在非 1 时打日志。
- 值本身是 opaque 的（189 = 客户端自己的「已跳过」），服务端不解释、只存。

所以实现在 `world.cpp`：`role.guide_state`（schema v15）+
`OnRoleGetGuideState`（回 u16）/ `OnRoleLogGuideState`（存、不回包）/
`OnRoleSetGuideState`（存、回 1）。0x2798 在 `ShouldAnswer` 里静音，避免多一帧
0x2799（客户端没注册它）。

### 3. 真机验收（两次冷启动）

- 冷启动 #1：主城弹「新的冒险开启了…」→ 点 `点击继续`（`0x2798=1`）→
  `跳过引导`（`0x27AB=36`、`0x2798=189`）→ 库 `role.guide_state = 189`、
  `user_version = 15`。
- 冷启动 #2：直接进主城，**没有再弹引导**（同一台模拟器、同一账号）。
- 新角色仍然是 0（`vertical_slice` 3c 断言 `0x27A9 = 0`），所以不是「一刀切关闭
  引导」，只是把客户端报过的进度记住。

### 4. 断言

- `vertical_slice` 3c（现在 115 条）：`get=0` → `log=189` → `get=189` →
  `set(7)=1` → `get=7`。
- `persistence_check` 阶段 14（现在十四阶段 77 条）：记 189 → SIGKILL → 仍 189；
  `set(42)` → get 42 → 重启仍 42。

## 2026-11-09 —— 探路：赛场/竞技场入口可用（下一步选型的依据）

做完引导持久化后顺手点了一下底栏 `赛场(984,2119)`（function type 724，
`xml/functions` 里 `name="赛场"`、`level=10`，图标是 `command_pvp0*.png`）：

- **面板能开**：「竞技场」卡片 + 3V3/华丽大赛/异星战场/排位赛/海洋的珍宝
  （后五个分别锁 45/50/65 级，角色 12 级只有竞技场可点）。
- 竞技场卡片右上角就是 `剩余次数: 0/15`（服务端没发过这个数，客户端本地默认 0），
  点进去是竞技场主面板：`剩余次数:0/15`、`下次恢复:00:00`、
  `距离下次领奖 07:02:17`、`当前排名:0`、`历史最高:0`、今日奖励 80钻石/20/20，
  左上 `VS 战报` / `商店` / `成就`。
- 面板创建时客户端发 `cs_pvp_get_list`（0x2A31），我们的 stub 回 26 字节零 →
  **对手列表整片空白**（面板其余部分是好的）。日志：
  `[cs_pvp_get_list] (no params)` + `cmd=0x2a31 in=0B -> out=26B`。

客户端侧的命令族很小（`TK_DataPVPManager`）：`cs_pvp_get_list` 0x2A31、
`cs_pvp_fight(u32 target, u16)` 0x2A34、`cs_pvp_free_fight(int,int,string)` 0x2A3B、
`cs_pvp_get_free_fight_level()` 0x2A3D；冠军赛的 `eight_replay` 是另一个模块
（45 级才开）。所以「竞技场」是一个入口真实、面板已开、只差协议的模块，
适合当成 M13。

## 2026-11-09 —— M13 切片 1：竞技场对手列表（`c8bce43`）

### 1. 先钉 0x2A32 的真布局（`sc_pvp_get_list @0x1c764dc`）

反编译整段（0x1c764dc–0x1c76cdc），读的顺序就是线上的顺序：

```
u16 -> TK_DataPVPManager+0x18   (getRoleRank；PM_ChampionshipFunctionDialog 的 当前排名 也用它)
u16 count
count x {
  ReadUINT32 -> TK_DataPVPRank+0x18  setRoleID        @0x18a17d4
  ReadUINT8  -> +0x1c               setIsMale        @0x18a17e4
  ReadUINT16 -> +0x1e               setRoleLevel     @0x18a17f4
  ReadUINT8  -> +0x20               setRoleTitle     @0x18a1804
  ReadString -> +0x48  (u16 长度 + 字节)
  ReadUINT128-> +0x28               setRoleFightPower@0x18a1934
  ReadUINT16 -> +0x38               setRoleRank      @0x18a180c
  ReadUINT32 -> +0x3c               setHead          @0x18a181c
  ReadUINT8  -> +0x40               setVip           @0x18a182c
}
u16 -> TK_DataPVPManager+0x1a   (setBestRank / 历史最高；count==0 也读)
```

两个容易看错的点：

1. 编译器把每个 store 挪到 out-of-line 块里，`Read*` 返回 1 时**跳到 store 块**，
   块尾再跳回“下一个读”。线性扫函数会把顺序读反，必须跟成功边。
2. `ReadUINT128 @0x1128fa0` 先读 8 字节再读 8 字节、各自 `SwapInt64`；
   `uint128_t+0` 是高 64 位（`uint128_t(u64) @0x115fa14` 把参数写 `+8`，
   `operator double @0x115fa30` 做 `high*2^64+low`）。所以战力是**高 64 位在前**，
   和 `WriteGerSnapshot` 的写法一致。

另外：只有 `rank == 11 || rank > 15` 时客户端才用本地数据给自己补一行
（`0x1c7699c` 的 `cmp #0xb` / `cmp #0xf`），这一行不走网络。
`canFight(own,target) @0x1c76488`：`own > 6` 时要求 `0 < own-target-1 <= 4`，
`own <= 6` 时要求 `target <= 6 && target != own`；不满足的卡标灰（`+0x41=0`）。

补充确认（之前一直没对上的“handler 为什么 skip 3 再读 cmd”）：
socket 收包先吃掉 4 字节长度，把 `[kind][cmd][payload]` 交给
`SerBuffer::Write`，而 `Write` 自己会**加一个 u16 长度前缀**，所以 handler 里的
`SkipUINT16`+`SkipUINT8` 正好跳过 `[len][kind]`，`ReadUINT16` 读到的就是
`[cmd]`，之后 `sc_*` 读到的第一条数据就是 payload 起点。**回包不需要在 payload
里再回显 cmd**，现有写法是对的。

### 2. 面板其余两行数字的来源

- `剩余次数: %d/15`：`PM_ChampionshipFunctionDialog::init @0x1205af4` 读
  `TK_RoleData::getPVPTimes`（`+0xf0`），15 是写死的。
  `+0xf0` 就是 `cs_role_info` 的第 20 字段 `setPVPTimes`。
- `当前排名`：同一个 init 读 `TK_RoleData+0xa0`（`setRoleRank`，第 55 字段）；
  `0x2A32` 到来后 handler 再用 `TK_DataPVPManager+0x18` 重刷一次。
- `历史最高`：`TK_DataPVPManager+0x1a`，也就是回包尾部那个 u16。
- `下次恢复`：`+0xe8`（第 33 字段 `setNextPvpcvTime`），运行期由
  `sc_role_update_pvptimes`（**0x2784**，`{u16 times, u32 time}`，
  解析器 `@0x1e322f0`）刷新；0x277A 是买体力的回包，别混。

### 3. 服务端

- `World::OnPvpGetList`：rank/best 取 `role.pvp_rank`/`pvp_best_rank`
  （schema v16，默认 2000），5 个 NPC 的排名 `rank-1..rank-5`，等级 = 角色 ±2，
  战力 = 本队 `Σ(attack*2+hp) × 92/98/104/110/116%`。
- `WriteRoleSnapshot` 第 20 字段改 `kArenaDailyTimes = 15`、第 55 字段改
  `role.pvp_rank`（只读，不落库）。
- 不动的：`ShouldAnswer` 不需要特判，0x2A32 = 0x2A31 + 1。

### 4. 真机（2026-11-09 17:5x）

服务端重起（v15→v16 迁移）→ 冷启动 → 赛场 `(984,2119)` → 竞技场卡 `(540,340)`：

- 赛场卡片上 `剩余次数` 已经变 `15/15`（之前 `0/15`）——role_info 第 20 字段生效；
- 竞技场面板：`当前排名: 2000`、`历史最高: 2000`、`剩余次数:15/15`；
- 5 行对手：小智 rank1999 lv13 战力1.94千、小遥 1998 lv12 2.07千、小刚 1997 lv12
  2.20千、小霞 1996 lv13 2.32千、阿渡 1995 lv14 2.45千，`决斗` 按钮全亮；
- 列表末尾客户端自补的一行 `vsh11106 排名:2000 战力2.11千`（本地数据，符合预期）；
- 头像位显示 `会员1/会员2/会员3` 兜底图：`head=0` 时客户端用默认头像。要换成
  真实头像得先找到 `head` 的取值表，13.2 再做。

### 5. 断言

- `vertical_slice` 3d（117 条）：`0x2A31` 的 rank/best/count、5 行 rank
  递减 1..5、每行 role_id/level/name/fight_power 非 0、`Reader` 正好读完；
  role_info 第 20 字段 = 15、第 55 字段 = 2000。
- `persistence_check` 阶段 15（79 条）：原名次 2000 的阶梯 → 直接改库
  `pvp_rank=1234/pvp_best_rank=1200` → SIGKILL 重启 → 快照 1234、`0x2A32`
  rank 1234 / best 1200 / 阶梯 1233..1229。

## 2026-11-09 —— M13 切片 2：竞技场能打了（`cs_pvp_fight`）

### 1. 0x2A35 的真布局（`TK_DataPVPManager::sc_pvp_fight @0x1c76278`）

```
u8 status
status == 1:
  u16 flag            (0x1c7633c cbz -> return 1，不建场景；1 = 后面跟 fight 包)
  structDatas        (TK_NetStructFight::sc_fight_request @0x1d9bcb4 -> structDatas
                      @0x1d9b334：u16 兵表数 + 每兵 13 字段 + u32 动作数 + u8 win)
  u16 new_rank       (-> TK_DataPVPManager+0x18；**只有 win 才**写 p_result_ranking+0x10)
  u32 竞技场奖章      (TK_SceneGame::scene(fight, ranking, w2, w3, bg) 的 w2)
  u32 徽章            (w3)
  u32 reward gold    (-> TK_DataPVPManager+0x1c，getRewardGold)
```

请求体 `cs_pvp_fight @0x1c7617c`：`WriteUINT32(target)` + `WriteUINT16(rank)`。
`rank` 是那一行显示的排名（`TK_NodePVPInfo::onFightClicked @0x1dee674` 传
`TK_DataPVPRank+0x18` 和 `+0x38`），服务端拿它判「排位已经变化」。

status 语义（字符串在 rodata 里）：

| status | 客户端行为 | 字符串 |
|---|---|---|
| 1 | 建 TK_SceneGame + 结算页 | — |
| 2 | `TK_Message::showMessage(3 个参数)` | `发起决斗失败，对方训练师的排位已经变化，请重新选择。` + `确定` |
| 3 | 静默 return 1 | — |
| 4 | 只打日志 | `sc_pvp_fight fail. errcode:%d` |
| 5 | 提示 | `发起决斗失败，不能决斗自己` |
| 6 | 提示 | `发起决斗失败，点的太快了，上一次战斗还在计算中` |

结算页的两个奖励图标：`徽章`（currency type 3 = `setReputation +0x80`）和
`竞技场奖章`（type 11 = `setPvpPoint +0xa0`）。所以回复里的两个 u32 是
**奖章 / 徽章**，不是经验/金币——M9_ECONOMY 那张 currency 表就是这么对上的。

顺带修正一个旧误读：`setRoleRank` 写的是 `+0x1a4`（不是 `+0xa0`），
`+0xa0` 是 `setPvpPoint`；`role_info` 第 55 字段（`setRoleRank`）驱动面板的
`当前排名`，第 47 字段（`setPvpPoint`）才是竞技场奖章。

### 2. 服务端

- `role.pvp_day` / `role.pvp_used`（schema v17）：每天 15 场，跨天回满；
  `role_info` 第 20 字段发 `15-used`。
- `role.badge` / `role.pvp_point`（schema v18）：胜 = `100×等级` 徽章 +
  `20×等级` 奖章；`role_info` 第 9 字段发徽章、第 47 字段发奖章；
  `0x277D` 的第二个 u64 现在发真的徽章（顶栏第三格是积分，不显示徽章）。
- 对手 = 玩家首发精灵的同种精灵，等级 = 首发精灵等级 + 该行 `level_offset`
  (0/0/1/1/2)（面板显示的 `等级` 是角色等级 + offset，是「训练师等级」）。
- 胜：`pvp_rank = 对手排名`、`pvp_best_rank = min(...)`；败：都不动；
  无论胜负扣 1 次，扣完 status 3。
- 回包后推 `0x2784 {u16 次数, u32 0}`：面板 `timeTick` 每秒重读
  `getPVPTimes`，所以 `剩余次数` 实时变；`当前排名/历史最高/列表` 只在
  面板重建（init 重发 0x2A31）时刷新。

### 3. 真机（2026-11-09 19:2x）

- 冷启动 → 赛场 → 竞技场：`剩余次数:12/15`（上一轮输的那场也算），
  `当前排名:1998 / 历史最高:1998`（切片 1 的 2000 已经被打赢两场）。
- 点第 2 行 `小遥` 的 `决斗`（(894,930)）→ 战斗 → **胜利** 结算页：
  `徽章 700 / 竞技场奖章 140 / 排名变化 1998→1996`（服务端日志
  `arena fight ... win=1 medal=140 badge=700 times_left=11` 一致）。
- `确定`(540,1580) → 回面板 → 弹「恭喜你！竞技场排名提升！1998 ➡ 1996
  提升了2名」→ `确认`(500,1425) → 面板 `剩余次数:11/15`（实时），
  `当前排名` 还是 1998（旧值）。
- 退出面板再进：`当前排名:1996 / 历史最高:1996`，列表 1995..1991，
  自己那行 1996；赛场卡片也变 `11/15`。库：
  `role 1 = pvp_rank 1996, pvp_best_rank 1996, pvp_day 20261109, pvp_used 4,
  badge 700, pvp_point 140`，`user_version=18`。
- 顶栏：`0x277d out=16B` 推了（金币 + 徽章），但顶栏第三格是积分，仍然显示 0；
  徽章要去看商店/成就里的余额。

### 4. 踩到的坑（写进 M13_ARENA.md §6）

1. **失败必现的假「排名提升」弹窗**：`p_result_ranking+0x10` 只在 win 时被写，
   失败时是 0，回面板后客户端弹「2000 ➡ 0 提升了2000名」。客户端逻辑，服务端
   改不了（回包里发当前名次没用，那条路径只在 win=1 时消费）。
2. **结算页 `确定` 的命中区在 y≈1580**，不是按钮上沿 1500；我按 1500 时
   点到过 `阵容对比`：它把 `RoleData+0x140` 设成 4 再 popScene，
   `TK_SceneMain::onEnter` 的 `w21==4` 分支调 `onChangeLayer(306)`，
   而 `PM_LayerCommand+0x1d8` 这个数组是空的 → SIGSEGV
   （tombstone_23：`CCArray::objectAtIndex+24` ← `onChangeLayer+248` ←
   `onEnter+1012`）。别点错按钮，正常 `确定` 不会崩。
3. 世界BOSS 的 `确定` 同样在 y≈1560-1580（同一套 PM_LayerAllResult 布局）。

### 5. 断言

- `vertical_slice` 步骤 20（122 条）：status 1 + flag 1 + 3 兵 + 动作数 0 +
  排名按胜负变化 + 奖章/徽章 > 0（胜场）+ 无尾字节；次数 15→14；
  `role_info` 第 9/47 字段正好涨回包数额；陈旧排名回 2、未知目标回 4 且不扣次数。
- `persistence_check` 阶段 16（81 条）：打一场 → 次数 14、名次/徽章/奖章落库 →
  SIGKILL 重启后全部仍在。

---

## 2026-11-10 · M15 新签到切片 1（0x4206 / 0x4208，schema v20）

### 入口与命令对

- 主城顶部 `签到` 图标 = `PM_NewDailyEntry`（`frida_ui_text.py --nodes` 打出的
  `tap=(692,466)`）；同屏的 `PM_DailyEntry (168,466)` 是旧的 113「每日签到」面板，
  两套不是一个东西。
- 面板 `PM_NewDailyRewardMainLayer`（`ccbfiles/gui_reward_daily_new.ccbi`），
  数据管理者 `PM_NewDailyRewardDataManager`。
- `cs_dSign_info 0x4206 / cs_dSign_sign 0x4208` 都在
  `PM_NewDailyRewardDataManager::onServerMsgRecv @0x1240620` 的 `cmd-0x4206` 跳表里；
  两者请求体都是空的，应答 = 请求 +1。
- `cs_dSign_info` 不是面板打开才发：`TK_SceneLoading::initDataOnFrame @0x1e49920`
  在登录时就调 `@0x123e198` 发一次，面板打开再发一次（真机日志两次 `cmd=0x4206`）。

### 字段（`objdump` 逐条读 `Read*` 的目的地）

`sc_dSign_info @0x123e258`：**没有 status 字节**，第一个 `u32` 就是 BirthDay。
`u32,u32,u32` → `+0x18/+0x1c/+0x20`；`u16 monthCount`；每行
`u32 startTime/u32 signBitmap/u16 signedDays/u8 monthRewardClaimed` → `+0x30` 数组；
`u8 TodaySignedMon(+0x24)`、`u32 LastMonSignDate(+0x28)`、`u16 n + n×p_rewardValue`
→ `+0x48`、`u16 +0x62`（LeftDrawCount）、`u16 +0x64`（PoolLv）、`u16 +0x66`
（PoolLvUpLeftTimes）、`u32 +0x6c`（ChipNum）。

`sc_dSign_sign @0x123e5e4`：`u8 status`（只认 1，其它 0x2379c30「已经签到过」）、
`u16 n`、`n×p_rewardValue`、`u32 ChipNum`。

`p_rewardValue` 是 `PM_RewardView::readRewardTemplateValue @0x1bc9a58`：
`u8 type`+`u32`；1 金币/20007、2 钻石/20008、3 徽章/20006、4/5=20005/20004、
6=exp、**7=道具（u32 高 16 位 id、低 16 位数量）**。

### 真机

- 面板：`2026-11`、周日起始日历、31 张日卡（奖励来自客户端自己的 `xml/sign`）、
  `累计签到: 0天`。
- 点 10 号卡 `(440,840)`：`0x4208 in=0B -> out=12B`，日志
  `dsign role=1 day=20261110 rewards=1 diamond=5000`，顶栏钻石 `9382→14382`。
- 关面板再开（重发 `0x4206`）：10 号卡「已签」、`累计签到: 1天`。
- 再点 10 号卡：`already signed`，回 1 字节 status 2（客户端弹「已经签到过」）。
- 过去未签日会弹「补签提示 / 消耗 N 钻石」（客户端读 `xml/sign` 的 `price`）；
  `0x420A` 还是零值桩，留给切片 2。

### 坑

1. 面板签完当场是「可领取」，**必须关掉再开**才显示「已签」；`sc_dSign_sign`
   不改客户端 bitmap，`0x4206` 才会。
2. `startTime` 必须是当月（`findMonthData` 只比 `tm_year/tm_mon`）。
3. 不要在 info 里发 31 份日奖励——日卡奖励是客户端本地表画的。

### 断言

- `vertical_slice` 步骤 21（+5 条）：空月 → 签到奖励与 `xml/sign` 一致 →
  道具进背包/0x2975 → 同日重复 2 → bitmap/`today_signed`/`history_total`。
- `persistence_check` 阶段 21（+5 条）：签到落 `daily_sign` 一行 + `user_version=20`
  → SIGKILL 后 bitmap/累计/货币不变 → 重复签仍 2。

---

## 2026-11-10 · M15 切片 2 补签（0x420A / 0x420B）

### 请求

`PM_NewNodeDailyReward::commit @0x1985e2c` 在客户端自己用
`TK_RoleData+0x88/+0x8c` 和卡片 `price` 比过之后发：

```
u32 monthStartTime   // [layer+0x1d8] = PM_EveryMonthData+0x18（当月任意一天）
u16 day              // [node+0x23c]
```

`monthStartTime` 只用来定位年/月；服务端按 `localtime(startTime)` + `day` 拼
`YYYYMMDD`，并用 `mktime` 回读拒绝 31 号落在小月这类非法日期。

### 应答 `sc_dSign_reSign @0x123ed1c`

```
u8  status   // 1 成功；2 = 钻石不足（0x2370c28）；3 = 已经补签过（0x2379c58）
u16 n
n × p_rewardValue      // 与 0x4209 同款
u32 chips    // 同“获得游戏币”槽，写 0
```

价格 = `xml/sign` 该天 `price`（钻石）；服务端只接受 `<= 今天` 的日期。

### 真机

- 面板上 9 号卡仍写「补签」，点 `(243,807)` →「补签提示 / 补签将会消耗200钻石，
  是否继续?」（客户端读 `price`，与 day 9 的 200 对上）。
- 点「继续」`(538,1404)`：`0x420a in=6B -> out=12B`，日志
  `dsign ressign role=1 day=20261109 price=200 ... items=1 total=2`；
  顶栏钻石 `14382→14182`，库 `item 20072 = 10000`（补签奖励）。
- 关面板再开：9 号卡「已签」、`累计签到: 2天`；库 `daily_sign` 两行
  `20261109/20261110`。
- 补签/签到的奖励弹窗都被签到面板盖住（`TK_MessageList::showMessageDetail`
  父节点 null），奖励已到账；不是服务端漏发。

### 坑

- 测试里 `time.struct_time.tm_mon` 是 **1..12**，`time.mktime` 的入参也是
  Python 的 `struct_time` 语义；别按 C 的 `tm_mon` 0..11 再 `+1`/`-1`，我第一次
  算 `ykey` 多加了 1 个月，SELECT 自然 0 行。
- 补签必须落**完整日期**，只存 `day` 会跨月串。

### 断言

- `vertical_slice` 步骤 21b（+4 条，合计 145）：补昨天 → 价格扣钻 + 奖励与
  `xml/sign` 一致 + 道具 0x2975 → 同日重复 3 → `history_total=2`、本月时 bitmap
  多一位。
- `persistence_check` 阶段 22（+3 条，合计 101）：钻石 0 时补签回 2 且不落行；
  充钱后回 1、扣费、落行；SIGKILL 后累计/拒绝/余额都在。

---

## 2026-11-11 · M16 切片 4–5（世界首领时段 / 0x4E8C 推送）与图鉴侦察

> 证据链的完整版在 `M16_TASK.md` §2.8 / §2.9 / §5；这里只记「为什么这么判断」
> 和当时真机看到的数。

### 切片 4：世界首领时段（`eda89c7`）

- `xml/task` 里 `3004`/`3003` 的 8 行（40019/40020/40033/40034/40047/40048/
  40065/40066）`condition=3004/3003`，描述是「12：30～13：30 / 20：00～21：00
  挑战一次世界首领」。条件本身不带窗口，窗口只能从描述里来——所以判定放在
  `OnNanmFight`：`LocalMinuteOfDay` 算本地分钟，比较半开区间 `[start, end)`
  （13:30 / 21:00 整点不算），命中才写 `role_daily(key=3/4)`。
- 行本身只把当天计数器读回来（`min(计数, value)`），不在列表刷新时判窗口——
  否则「12:45 打过、13:31 开面板」会显示可提交，真机对不上。
- `PKQ_DAILY_CLOCK=HH:MM` 只钉时分，日期照旧来自宿主时钟：persistence 阶段 30
  用它把 12:45 / 20:30 / 13:30 / 21:00 四个点钉死，跑测时刻与时区无关；非法值
  打一行警告后退回真实时钟。
- 真机：`PKQ_DAILY_CLOCK=12:45` 冷启动 → 世界BOSS 挑战 → 日志
  `nanm noon-window challenge role=1 day=20261111 minute=765` → 库
  `role_daily=(20261111,3,1)`；冷启动客户端后四张「可提交」，逐个领取后金币
  `114.51千→2.11百万`、`活跃值: 320`、`item 20038=320`。收尾 `pkill` + 干净 env
  再冷启动复验 320（持久化）。

### 切片 5：`0x4E8C sc_task_notify_change`（`e5b440c`）

- 布局用 `objdump` 反 `PM_TaskServerData::read @0x1bf8110` + 两个 handler 证实：
  `u8 type`（客户端读了就丢）、`u16 n`、`n×{u32 id, u8 status, u32 value}`、
  `u16 removed`、`removed×u32 id`。
- 调用点选在**五个日常计数器出口**：世界首领时段（只推命中窗口的四行）、竞技场
  `2011`、买体力 `131`+`145`、钻石出口 `145`（道馆买次数 / 钻石商店 / 补签 /
  钻石鼓舞）、领取后 20 个宝箱行。全部在 `SaveRole` 之后推，避免回包先于落库。
- 门控 `task_info_sent`：客户端没发过 `0x4E87` 的 socket 一帧都不推（persistence
  阶段 31 用新 socket 验）。
- 真机：12:45 打一场世界BOSS → `push cmd=0x4e8c out=41B`（四行 3004）→
  **不冷启动**开 `任务`/`每日任务`，四张已是「可提交」（这一轮以前必须重登）→
  领 40065 → 卡片当场「已完成」、金币 `2.11百万→2.61百万`、紧跟
  `push cmd=0x4e8c out=185B`（20 个宝箱行）→ 重开面板 `活跃值: 330`。
- **顺手修的 bug**：`RecordTaskClaim` 的幂等守卫是 `TaskClaimed()`（只看
  `status != 0`），日常行隔天重领时被它拦下、`task.day` 停在昨天，于是
  `EvaluateTask` 明天又算可领——**每天无限领**。改成 `daily` 行只要
  `day != 今天` 就覆写；persistence 阶段 28 加了「隔天重领后 day = 今天、
  第三次领被拒」。
- 真机观察：领取瞬间盒子会放「开箱」动画，截图看起来像变回可领，别拿那一帧
  当状态（重建面板回空箱）；`0x4E8C` 只重画宝箱，不重算「活跃值：N」文本。

### 图鉴侦察（`8650930` / `5866bdf`，零行实现代码）

- `PM_PokedexManager` 三条命令 + 一条推送的帧、两条记录布局、三张表全部解完，
  细节在 `HANDOFF_NEXT.md` §5.0.0；这里只记两个还没定的点：
  1. `p_collect_unit.state` 的枚举（0/1/2 还是 1/2/3）要在 `tableCellAtIndex`
     的 switch 里找；
  2. `pokedex_reward` 只有 12 个 rewardid（1001–1006、2001–2006），不是 `task_id`，
     大概率是 onBox1/onBox2 的 6+6 宝箱奖励，需在
     `PM_PokedexManager::getChapterRewardByIDEi @0x1b8eb2c` / `initReward @0x1b8ed80`
     里确认映射。
- **入口要小心**：主城底栅 `(241,1938)` 打开的是**宝典/手帐**
  （`PM_GerHandBookManager`），真机发 `cs_gerBook_info` 0x5AA1 +
  `cs_gerBook_timeLimitInfo` 0x5AB6；`cs_gerBook_*` 十条命令全是零值桩，所以
  面板空。图鉴收藏的入口不在这一排已知坐标里，下一刀先跑
  `tools/frida_ui_text.py --nodes` 把两个入口分开，别把宝典当图鉴重做。

---

## 2026-11-12 · M17 图鉴收藏切片 1（0x2D59 / 0x2D54，只读）

> 规格与缺口全在 `M17_POKEDEX.md`；这里只记「为什么这么判断」和真机看到的东西。

### 表与布局

- 图鉴的表不是 `xml/ger_handbook` 而是一张**没被前一轮认出来**的表：
  `xml/description/pokedex`（`pokedex2` 同内容）346 行 = 104 只精灵 × 3–4 个形态，
  字段 `id/gerID/area/shapecount/gerlight` 与 `PokeDexData` 的五个 getter
  （0x1762ed0–0x1762ef4：gerTypeID/area/shapecount/lightid/index）一一对应。
  所以 346 个格子是**客户端自己按表建的**，服务端只回答「哪些形态收了」。
- `p_collect_unit` 的线序用 getter 偏移钉死：`u32 taskID, u32 finish, u8 state,
  u8 type, u8 tag`（+0x18/+0x1c/+0x20/+0x21/+0x22）。前一轮交接写的
  `type, tag, state` 是反的；`create @0x1b8de7c` 的读取顺序也支持 state 在前。
- `p_ger_manual_unit` = `u32 gerTypeID, u8 gerManual, u8 tag`（+0x18/+0x1c/+0x1d）。
  `gerManual` 是形态位图（`shapecount` 1..4 → bit0..3），`gerTypeID` 是 general id
  （`PM_NodePokedex::init` 拿它查 `TK_GerManager::getGerTempleteByID`）。
- `xml/ger_handbook_task` 是 83 行（不是 79）：type 0 全部 / 1–6 二到七星 /
  7 Mega / 8 粉色 / 9 闪光 / 10–12 一二三转；`sum_max` 是完成上限。
- 主城底栏 `(241,1938)` 和 `PM_NodeGerHandBookEntry` 开的是**宝典**
  （function type 848 → `PM_GerHandBookInterface`，`cs_gerBook_*` 全是零值桩），
  不是 `PM_LayerPokedex`。图鉴窗口只有 `PM_LayerCampaign::onGerClick` /
  `onLightGerClick` 两个 `create(1)` 调用点，主城没有入口——面板渲染这一轮验不到。

### 真机踩到的坑：应答少一个 tag 字节

第一版 `0x2D55` 直接以 `u16 n` 开头，真机上五个 tab 全是 null。原因：
`sc_gather_manual_info_for_tag @0x1b8e09c` **先读一个 u8 tag** 再读数组，
拿它算 `manager+0x18+8*(tag-1)`；`n=22` 的高字节 0 被当成 tag=0，索引成
`manager+0x10`（那里非空）→ `cbz` 不跳 → 直接 return，一个字节都没解析。
补上回显后同一发请求立刻拿到 20/22/23/19/20 条与 `5020` 的 mask=1。
教训：`objdump` 读应答布局时，函数开头那次 `ReadUINT8` 也算字段，别只从第一个
`ReadUINT16` 开始数。

### 真机验证方式（面板入口不存在时）

`tools/frida_pokedex_state.py` 直接调面板 `init` 会调的两个请求函数
（`cs_gather_manual_info @0x1b8e6fc` / `cs_gather_manual_info_for_tag @0x1b8dfc0`，
注意是成员函数，`this` 要作为第一个参数传给 NativeFunction），等 2s 后读
`PM_PokedexManager` 自己的字段：

```
global n=83 [0]{id=1101 finish=0 state=0 type=1 tag=0} …   flags=0000
tag1 manual=20  tag2 manual=22 mask5020=1  tag3 23  tag4 19  tag5 20
```

这证明客户端按真实布局吃下了两帧（长度/顺序错一个字节，n 或 tab 就会对不上）。

### 断言

- `vertical_slice` 步骤 22k：`0x2D59` → 83 条单位（id/type 与表一致、5 星与全形态两组
  `finish=1`、`state=0`、`tag=0`）+ 4 个 0 标记 + 帧完整消费。
- `vertical_slice` 步骤 22l：五个 tab 的 tag 回显、形态数与 `pokedex` 表的 area 分组一致、
  只有 tab 2 的 `5020` 有 mask、collect 列表为空、帧完整消费。
- 合计 160 条（原 158 + 2）；`persistence_check` 仍 31 阶段 130 条（本轮不改库）。

---

## 2026-11-12 · 精灵成长面板前置确认（只探查，没写代码）

问的是「觉醒/升星/出售这些子面板好不好做」，先确认入口到底在不在。结论：**大部分在，
但有一个会把客户端打崩的桩**。

### 入口与可见 tab（真机，`vsh11106`）

- 底栏 `队伍` `(94,2119)` → `PM_LayerFormationMain`（`TK_LayerGerCommand` 下）。
- 精灵详情页可见 tab 只有 **4 个**：`属性` `(94/111,1300)`、`升级` `(245,1300)`、
  `进化` `(397,1300)`、`资质` `(543,1300)`。
- 节点树里还有 `专精/天赋/皮肤`（另一排）和 `觉醒 (700,1300)`、`晶体 (850,1300)`，
  但**屏幕上没有画出来**（截图只有 4 个 tab），当前等级/状态下不可达。
- `副宠` 按钮 `(854,1120)`、`布阵` 右上、`详情` 左上 `(73,503)` 都在。

### 各 tab 的行为

- `升级`（`PM_NodeGerLevelUp`）：材料格 + `CCMenuItemImage (540,887)`；面板本身是
  客户端算的，点它**不发包**。
- `进化`：`消耗` + `进化` 按钮 `(540,1433)`；点按钮**不发包**（材料不足/按钮灰）。
- `资质`：`资质道具 20/20`、`提升资质` `(876,1675)`；同样没有发包。
- **`详情` `(73,503)` 会发 `0x2902 cs_ger_intelligence_up_preview`，然后客户端 SIGSEGV**：
  ```
  Fatal signal 11 ... fault addr 0x120
  #00 TK_GerManager::sc_ger_intelligence_up_preview(SerBuffer*)+68
  ```
  原因是这条命令还是零值桩（`out=10B` 全 0），解析器按真实布局读字段时解引用空指针。
  **在做「资质/详情」之前必须先按真实布局实现 0x2902**，否则面板一开就崩。

### 对排期的影响

- 升级/进化/资质：**面板可达**，但要点亮确认按钮得先在库里播材料；协议上是
  `cs_ger_eat` / 进化 / 资质提升这几条，客户端在按钮按下时才发。
- 觉醒/晶体：**当前不可见**，先别做协议；等找到触发条件（等级/品阶）再说。
- 出售/升星：这个界面里没有可见按钮，可能在背包/精灵列表或详情页里，等 0x2902
  修好后进详情页再确认。
- 0x2902 是一个**独立小切片**（1 条命令 + 断言），适合当作成长系统的第一刀。

---

## 2026-11-12 · 批 0 第一刀：`cs_ger_intelligence_up_preview` 0x2902

> 背景：精灵详情左上「详情」一点就 SIGSEGV，卡住整个成长线。本刀只修这一条。
> 规格 `M18_GROWTH.md`，路线图 `PLAN_B.md` 批 0。

### 反编译结论

- 请求（`TK_GerManager::cs_ger_intelligence_up_preview @0x1ea34d4`）只有一个 `u64 gerUID`。
- 应答（`sc_ger_intelligence_up_preview @0x1ea35a4`）：
  `u64 gerUID`（**必须回显**）+ `u16 count` + `count × {u8 type, u8 attr, u32 value}`
  （`TK_ZItemAttribute::Read @0x1c91684`）。
- 崩溃根因不是「字段少」，而是**第一个 u64 是 0**：解析器拿它调 `getGerDataByUID`，
  返回 null 后直接 `ldr x0,[x0,#0x120]`，fault 0x120。老桩回 10 字节全 0，必踩。

### 实现与验收

- 服务端 `OnGerIntelligencePreview`：回显 uid + `count=0`（资质模型未做，先清空列表）。
- `vertical_slice` 步骤 24：uid 回显、rows=0、帧完整消费；整套 **161** 条。
- 真机：frida 直接调 `TK_GerManager::cs_ger_intelligence_up_preview(1)` →
  `call returned 1`、`GerData+0x120` 数组 0 行、进程存活；服务端
  `[world] ger intelligence preview role=1 uid=1 owned=1 rows=0`。
- **结论：详情页不再崩**；属性预览内容待资质模型（M18 §5）。


## 批 -1：自建 UI 面板（2026-11-12 10:0x）

**判据**（`PLAN_B.md` §5.0.A）：主城上画自己的面板、滚动、点出 3 条命令并显示回包。

**结果：达成**，工具 `tools/frida_dev_panel.py`。

```
$ ~/pkq-venv/bin/python -u tools/frida_dev_panel.py \
    --tap "210,1070 320,1070 430,1070" --assert-taps 2c9c,4e87,2d59 --no-screenshot
mode     create
ok       True
panel    0x74024efef0
items    5
lines    6
tap design=(210,1070) -> device=(354,402)
<0x2d5a pokedex_info 32B 00 53 00 00 04 4d ...  [83,0,1101,0,0,1,0,4]>
<0x4e88 task_info 32B 00 00 00 4c 00 00 9c 53 ...  [0,76,0,40019,512,0,0,156]>
<0x2c9d mail_unread 7B 00 05 04 00 00 00 00  [5,1024,0]>
assert      sent=3 replies=3 want>=3 -> PASS
```

数值交叉核对：收集任务 **83**（`M17_POKEDEX.md` 记的是 83 条收集任务）、
每日任务 **76**（`M16_TASK.md` 记的 76 条）、任务 id **40019**（`M16` 的世界首领时段行）。

**四次失败与根因**（前三次都表现为"面板在、点了没反应"）：

1. 脚本顶层 / `setImmediate` 里建 label → `ClassNotFoundException:
   org.cocos2dx.lib.Cocos2dxBitmap` → abort（frida 线程的 FindClass 走 boot classpath）。
   必须 `Interceptor.onEnter` 里同步做。
2. 先建菜单再挂 panel → `CCMenu::onEnter()` 没跑 → 触摸代理没注册。
3. **`CCMenu` 嵌在普通 `CCNode` 里永远拿不到触摸**，即使 order 修好了也不行；
   直接挂 running scene 才行。**这是本轮最大的时间黑洞。**
4. 上一轮点击测试留下的菜单项（tag 不同、位置重叠、同优先级）把点击全吃了。
   自建 UI 必须自净；调试时先确认屏幕上没有别的遗留项。

**另外两条从反编译拿到的事实**（省掉了猜）：
`SerBuffer` 字段是 `+0x08` 数据起点 / `+0x10` 终点 / `+0x20` u32 读位置；
线路整数**大端**（`SerBuffer::ReadUINT16` 读完调 `ByteOrder::SwapInt16`）。
`SocketRequest` 的 vtable 在 Ghidra 地址 `0x29f78b0`，**含 imageBase，运行时偏移
是 `0x28f78b0`**——直接写 Ghidra 数值会跳到未映射内存。


## 批 0 第二刀：升级 / 升星确认命令（2026-11-12 11:0x）

**做法变了**：不再"往库里播材料再抓包"，而是**直接读反编译代码定布局**——
`cs_ger_eat` 的语义是从调用点 `TK_LayerBerryItemUse::addNum @0x1dbeec8` 读出来的
（`u64 精灵uid / u32 果实itemId / u32 数量`），升星的两个 uid 是从
`sc_ger_up_rank @0x1fad5b0` 的 `removeGerByUID(材料)+getGerDataByUID(精灵)` 反推的。

**结果**：`vertical_slice` +3（164）、`persistence_check` +3（133），全绿。

```
[PASS] cs_ger_eat spends one berry and moves the spirit's exp — status=1 exp=372->72 level=6->7
[PASS] cs_ger_eat rejects a stack the role does not own — status=2
[PASS] cs_ger_up_rank rejects a missing material and echoes both uids — status=2 uid=1 material=0
[PASS] cs_ger_eat pays exp to the spirit and reports success — status=1 exp=152->252
[PASS] cs_ger_up_rank consumes the duplicate and raises the survivor's star — star=5->6
[PASS] the material is gone from the database and the growth survived restart — left=1 dup=0
```

**发现并修掉的真 bug**：`Repository::SaveGers` 只 INSERT/UPDATE，不删除从
`role->gers` 里移除的精灵。写升星的持久化断言时暴露的——材料行还在库里，
`LoadGers` 下次登录把它读回来，等于**升星材料白送、可以无限升**。
现在 `SaveGers` 以内存为权威做对账删除。以后接「出售」「进化」不会再踩。

**服务端自定的规则（已写进 M18 §4.1）**：每颗经验果 100 经验、升级消耗
`100 + 50*level`、封顶 100 级。真实经验表还没在 `decoded_xb` 里定位到
（`xml/general` 只有基础数值），所以先按一条**写在文档里**的规则跑；换真表只改
`GerExpForLevel` 一个函数。

**还没做**：进化的确认命令。候选（都在协议表里）：`cs_ger_second_up_rank` 0x28F8
（转形态，对应详情页那条"原始/一转/二转形态"链）、`cs_uniqueGer_evolve` 0x5F51、
`cs_gerBless_life_evolution` 0x5DC8、`cs_combine_evolution` 0x33A0。要先用
`PM_NodeGerLevelUpItem` / 进化 tab 的实际调用点定位到哪一个。


## 进化 tab 定位（2026-11-12 12:0x）——负结果，但收敛了

先建了工具 `tools/frida_send_probe.py`（hook `SocketClient::Send`，解析 SerBuffer，
打印 cmd / 期望应答 / 长度 / body / 调用者）。

**踩的坑**：第一版把出帧帧头当成 `[u8 mode][u16 cmd]`，并拿 `SerBuffer+0x20`（**读**位置）
当已写长度——请求构造方从不读自己的 buffer，所以 pos 恒为 0，于是每一帧都被 `pos<3`
丢掉，表现为"探针一声不响"。对着一个心跳帧 `00 05 00 27 1d` 才看清真帧头：
**`[u16 BE 总长][u8 flag][u16 BE cmd]`**（和服务端 `frame.hpp` 一直写的一致），
已写区间是 `[+0x08, +0x10)`。

**定位结论（确定）**：在精灵成长面板里切到「进化」、连点「进化」按钮和「素材 +」，
**30 秒内一帧都不发**，只有心跳 `0x271d`。所以进化确认按钮是"材料不足就不发"的
客户端逻辑。要抓它必须先让客户端认为材料够。

已排除（不重复劳动）：`PM_NodeGerRankUpNewPanel`（按星级分支到
second/batch/up_rank/pinkger，是**升星**）、`TK_LayerGerCommand`
（只处理 type 0x15/0x16）、`PM_LayerGerGrowMain`（只有 `onAttrClick`，是**属性**子页）、
`PM_LayerUniqueGerEvolve` / `PM_LayerLifeEvolution` / `PM_NirvanaRoleMainLayer`
（分别是独特精灵进化 / 祝福生命进化 / 涅槃合成）。

**下一步（确定入口）**：`PM_NodeFormationGerRankUpCostIcon`（素材格）的 `init` 里
有 `ItemManager::getItemEntityCount` + `getItemTempleteByID`，从那里读出它要的
item id → 播进 `data/pkq.db` 的 `item` 表 → 冷启动 → `frida_send_probe.py` 抓包。

---

## 2026-11-12 批 0 收尾：资质模型 + 「进化」定案 + 精灵记录 151→78

**这一节是上一节（进化 tab 负结果）的更正与新证据**，规格已落 `M18_GROWTH.md` §4.2/§4.3。

**1. 「进化」不用再抓包——它就是 `0x28B8`。** 反编译链条：

```
PM_LayerFormationMain::onEvoClick @0x163806c → *(this+0x1d8) = 7, resetMenuSelect(...,3)
PM_LayerFormationMain::RefreshCurrentLayer @0x1636680 case 7
   → PM_NodeGerRankUpNewPanel::create(gerUID, cardNode, delegate)
PM_NodeGerRankUpNewPanel::onCommit @0x1b4e804
   材料数组(this+0x288) 为空 → return；否则 cs_ger_up_rank(uid, 材料[0])
```

真机复核：点 `(397,1300)` 后 `frida_ui_text.py --nodes` 打出的类名是
`PM_NodeGerRankUpNewPanel` + `PM_NodeGerRankUpInfo`。上一节「已排除」的第一个类
**正是**这个 tab 的面板——本客户端把「进化」和「升星」放在同一个面板
（`sc_ger_up_rank` 的成功动画在品质 9/0x13/0x18/0x1d 时叫 `"evolution"`）。

**2. 资质（aptitude）模型来自客户端自己的表**，不用发明规则：

- `xml/ger_intelligence/ger_intelligence_level`：85 行，`exp` 是**累计**阈值
  （`PM_NodeGerIntelligence::onResetWnd` 的画法 `(exp-level.exp)/(next.exp-level.exp)`），
  `attr_addition` 是万分比（100 = +1%，面板印 `×0.01`）；
- `xml/ger_intelligence/ger_intelligence_item`：20327 → 5000、20328 → 10000，
  即经验**倍率** ×1.5 / ×2.0；
- 代价 10× 20326（`"%d/10"` + `canIntelligenceUp` 的 `>9`）；
- 公式（面板自己的投影）：`gain = 祭品.exp × (exp_addition/10000 + 1)`，
  `目标.exp += gain`，等级查表。

服务端：`World::OnGerUpIntelligence`（0x2900 → 0x2901，**status 0 = 成功**，
和 0x28b7/0x28b9 相反）、`Catalog` 两张表、`ger.intelligence_lv/exp`（schema v25）、
`0x2903` 的加成行（攻击 = server attr 2、生命 = server attr 3）、
成功后补 `0x2976`（新道具数）+ `0x28be sc_ger_del`（删祭品）。

**3. 精灵记录的真实长度：78 字节（含 uid 86），不是 151。**
`GerData::copyData @0x1fae0a8` 的 16 个顶层字段，逐条沿**成功路径**重读：
`u16 type, u16 qual, u16 level, u64 attack, u64 hp, u128 power, u64 exp, u64 proMean,
u16 觉醒行, u16 伤害率行, u32 skin, u32 speed, u8 artifact, u8 intelLv, u64 intelExp,
u16 命格行`。旧表是线性扫描（把失败路径重复的读也数了，`u128` 出现两次就是证据），
前 54 字节偏移恰好相同，所以单精灵一直看着对；**多精灵时第二只会从第一名中段开始解析**。
真机用 `TK_GerManager+0x168` 的 `std::map` 直接读回来核对：

```
{'count': 2, 'gers': [
  {'uid': 0x1,  'type': 5020, 'qual': 5, 'level': 7, 'intel_lv': 19, 'intel_exp': 15000},
  {'uid': 0x31, 'type': 5020, 'qual': 5, 'level': 7, 'intel_lv': 3,  'intel_exp': 500}]}
```

两只全对。

**4. 真机读数（2026-11-12 14:2x–15:0x，冷启动后 `队伍(94,2119)` → `资质(543,1300)`）**：

| 动作 | 客户端 | 服务端 |
|---|---|---|
| 开面板 | `精英IV` / `属性加成：18.00%` / `1240/1540` / `星之石 12/10` / 副宠门槛 `稀有IV` | — |
| 点「详情」(89,483) | 详情层 `资质属性加成统计`：`攻击: 70`、`生命: 262` | `preview ... level=19 rows=2 attack+70 hp+262` |
| 发 0x2900(1,50,20328) | `准神I` / `属性加成：20.00%` / `60/1740`；精灵数 2→1 | `up_intelligence ... status=0 level=21 exp=17000 +1000` |
| 同上之后 | `getItemEntityCount(20326)=2`、`(20328)=1`；切 tab 后 `星之石 2/10` | — |

**踩的坑（新）**：

1. **frida 偏移 = Ghidra vaddr − 0x100000**。写成 `base.add(0x1fa4df0)` 会落到别的函数，
   症状统一是 `Error: access violation accessing 0x1`（浪费了两轮探针）。
2. **`NativeFunction` 不能在 frida 自己的 JS 线程里调**（`setTimeout` 里也不行），
   必须在 `Interceptor.onEnter`（GL 线程）同步执行——和 `CLIENT_HARNESS.md` §9 同一条。
3. **`0x2903` 的行必须发服务端属性 id**：发客户端 id 2 会命中
   `serverAttrToClientAttr` 的键被映射成 1，于是两行都印「攻击」（真机踩到）。
4. **push 是应答之后才发的**：`0x2901` 的处理器当场重画面板，所以「星之石」原地还是
   旧值，切 tab 重画才更新（`ItemManager` 里的数已经是对的了）。
5. `TK_GerManager` 的 `std::map` 在 **+0x168**（不是 +0x160）：
   color@+0、parent@+8、left@+0x10、right@+0x18、count@+0x20，节点 key@+0x20 /
   `GerData*`@+0x28。

---

## 2026-11-12 批 1 转生：命令、模型、道馆 11–16，以及一个把"转生等级"当成"竞技场排名"的 bug

规格 `M19_TRANSMIGRATION.md`。全部从反编译读出，真机只做回归。

**1. 命令**：`cs_role_can_transmigration` **0x27B7** → `0x27B8`（**7 × u32**：
canRank / battleNormal / battleHard / needLevel / needGer / needNormal / needHard，
`TK_RoleData+0x1a8..+0x1c0`）；`cs_role_do_transmigration` **0x27B5** → `0x27B6`
（一个 u32，**1 = 成功**）。

**2. 先修的真 bug（重要）**：`sc_role_info` 第 55 个字段是
`TK_RoleData::setRoleRank = +0x1a4`，也就是**转生等级**；我们一直往里写
`role.pvp_rank`。frida 实测：

```
修前 {role_rank: 1996, can_rank: 0, ...}     ← 1996 就是 pvp_rank
修后 {role_rank: 0,    can_rank: 1, battle_normal: 27, need=(50,0,1,0)}
```

客户端以为已经转生过 ~2000 次，于是 `PM_LayerFormationMain::init` 那句
"`getRoleRank()==0` 才问 0x27B7"永远不成立——**转生面板的条件从来不会被请求**。
竞技场面板的「当前排名」读的是 `0x2A32` 帧头（`TK_DataPVPManager+0x18`），
不走快照，所以把第 55 槽改成 `role.role_rank`（schema **v26**）不影响竞技场；
`persistence_check` 阶段 15 现在断言"改库里的 pvp_rank 只影响 0x2A32"。

**3. 模型**（官方要求表不在任何 decoded 文件里，所以写死在 `world.hpp` 并写明）：
`needLevel = 50`（= `cs_version` 的等级上限）、`needNormal = 1`、
`needGer = 0`（mega 精灵未建模，客户端判 `0 < megaGerNum`，0 恒显示勾）、
`needHard = 0`。`battleNormal/battleHard` 用 `StageProto.page` 分组统计已通关副本。

**4. 道馆 11–16**：表里 11–16 的 `lockdesc` 是「通关**转生后**普通副本第N章解锁」，
而客户端只是把服务端下发的 state 画出来（`PM_DojangManager::getChapterState` 就是读
那份 map），所以门槛在服务端：`chapter.id >= 11` 额外要求 `role_rank > 0`。
我们只有一套章节，用"已转生"代表"进入第二段剧情"，见 `M19` §2.3。

**5. 真机读数**（15:2x–15:4x，库里播等级 50 + 副本 + 道馆 1–10）：

| 时刻 | 客户端 | 服务端 |
|---|---|---|
| 登录 | `role_rank=0`（修前 1996） | — |
| 队伍页 init | 7 槽 = `can 1 / normal 27 / hard 0 / need (50,0,1,0)` | `can_transmigration ... can=1` |
| 发 0x27B5 | `role_rank` 0→1、`can_rank` →2 | `do_transmigration role=1 rank 0 -> 1` |
| 再拉 0x27F5 | 道馆 state：1–10=3、**11=2**、12–16=1 | — |

**没做到的**：训练师页那个「转生」按钮本身没点到（`PM_LayerMainTrainerRank` 由
`PM_LayerFormationTrainerEquip::onServerMsgRecv` 在 0x27b8 时创建，而这一轮没在场景树里
定位到"训练师装备"那个 tab——两排 tab 的 label 与 `resetMenuSelect` 索引对不上）。
本轮用客户端自己的发送函数 `TK_RoleData::cs_role_do_transmigration` 代替了那次点击
（按钮回调就是它，唯一守卫 `+0x208 == 1` 即 canRank==1，已验）。下一个会话补一次点击。

## 2026-11-12 批 2 图鉴切片 2：`p_collect_unit` 原来是宝箱行，不是收集任务

### 1. 起点：切片 1 把 83 条 `ger_handbook_task` 塞进了 0x2D5A

切片 1 的假设是「0x2D5A 的全局列表 = 图鉴的收集任务列表」。重新读反编译之后这个假设
站不住：

- `PM_PokedexManager::sc_gather_manual_info @0x1c8e7c8` 把行塞进 `manager+0x78`，
  唯一的读者是 `PM_LayerPokedex::onResetWnd @0x1866a54` / `onBox2 @0x1863e18` ——
  两处都是**箱子**逻辑（取第一条 `type` 匹配的记录画公共宝箱、把它的 `taskID` 交给
  `getChapterRewardByID @0x1c8eb2c`）；
- `xml/ger_handbook_task` 的唯一读者是 `PM_GerHandBookManager::initTaskConfig
  @0x13cdf94`（**宝典**窗口），字段是 `task_id/task_type/sum_max/task_des`，
  和 `p_collect_unit` 的 `taskID/finish/state/type/tag` 没有一条对得上；
- per-tab 的 collect 列表在 `PM_LayerPokedex::checkOne @0x1865ed0` 里只接受
  `tag == 当前 tab` 的记录，也就是「当前 tab 的宝箱」——不是任务。

于是 83 条任务行被**误当成 83 个宝箱**：面板会拿第一条（1101）去
`getChapterRewardByID(1101)`，查不到就显示空奖励。切片 1 之所以没崩，只是因为
面板打不开（§4.6）。

### 2. 六个宝箱与 12 行奖励

`xml/pokedex_reward` 是 12 行（1001–1006 / 2001–2006），两组内容完全一样：
1001 ≡ 2001 的奖励恰好等于 1002–1006 五个箱子的并集（钻石 8000 = 1000+2000+3000+
4000+5000，六个碎片全覆盖），而 `PM_LayerPokedex` 有一处 `0x25c` 模式位（战役的
`onLightGerClick` 传 1）在 `onBox1`/`onBox2`/`checkOne` 三处都按 `type==1`（普通）/
`type==2`（闪光）二选一。所以：**1001 = 五页全收齐、1002–1006 = tab 1–5，
2001 组是闪光同一套**。`state` 枚举也定了：`onServerMsgRecv` 领取成功后把 unit 置 **2**、
`onBox2` 只在 **1** 时给「领取」按钮、`checkOne` 按 0/1/2 选三张图。

### 3. 实现

- `catalog.cpp`：解析 `xml/pokedex_reward`（`initReward` 的键就是 `rewardid`）、
  `area → ger ids` / `ger id → area` / `gerlight → area` 三个索引、全部五页并集；
  `ger_handbook_task` 改名为 `handbook_tasks_`（留给批 3），日志分开打；
- `world.cpp`：0x2D59/0x2D54 改成发宝箱行；新增 `OnGatherManualCollectDraw`
  （校验箱 id → 已领 / 未达成 / 未知 → `GrantRewards` + `PushItems` + 落库 + 应答 +
  0x2D57 + `PushCurrency`）与 `PushPokedexUpdate`（公共箱子跳过：0x2D57 的解析只
  遍历五个 per-tab 槽）；`SessionState::pokedex_info_sent` 做推送门控；
- `domain.hpp` / `repository.cpp`：schema **v27** 的 `pokedex_claim`
  （`(role_id, box_id)` 主键，一箱一行）。

### 4. 断言

`vertical_slice` 22k/22l 改成宝箱语义、新增 22m（172 条）；`persistence_check`
phase 35 三条（144 条）：播 tab 2 的 22 只精灵 → 箱子变可领 → 领取回 `1` + 三条奖励行
与表逐条相等 → 再领回 `3` → 0x2D57 推送 `s2` → 重启后行还在、公共箱子仍 `s0`。

### 5. 真机（12381 = HEAD / schema v27，17:2x）

`tools/frida_pokedex_state.py`：`global n=2 [0]{1001,22,0,1,0} [1]{2001,0,0,2,0}`、
五个 tab 的 `collect=2`、`tag2 mask5020=1`。

`tools/frida_pokedex_claim.py 1003`（GL 线程里调
`PM_PokedexManager::cs_gather_manual_collect_draw`）：

```
before tag2 ... collect=2 {1003,22,s1,t1,g2} {2003,0,s0,t2,g2}
fired cs_gather_manual_collect_draw(1003)
after  tag2 ... collect=2 {1003,22,s2,t1,g2} {2003,0,s0,t2,g2}
```

服务端 `pokedex claim role=1 box=1003 area=2 light=0 ok rewards=3 coin=20000000
diamond=2000 ... items=1`，`cmd=0x2d5b in=4B -> out=18B`，`push cmd=0x2d57 out=15B`。

**为什么 `s1 → s2` 只能来自推送**：GatherData 槽位是「只填一次」
（`sc_gather_manual_info_for_tag` 第一行 `if (slot != 0) return`），0x2D5C 的应答由
`PM_PokedexManager::sc_gather_manual_collect_draw` 读一个状态字节后弹 message，
把 unit 置 2 的是 `PM_LayerPokedex::onServerMsgRecv`（没有这个 layer）。所以这次
读回的变化是 0x2D57 在客户端里就地合并的证据，其余四个 tab 与公共箱子一个字节没动
（增量语义）。

### 6. 两个客户端侧的坑（记录，不修）

- 公共宝箱进度条分母是 `manager+0x70` = `xml/description/pokedex` 的**行数** 346
  （构造函数里写死）；per-tab 分母 `manager+0x48+4*tab` / `+0x5c+4*tab` 全库没有写入点，
  恒 0（除零）。判据只能是领取状态。
- `0x2975`/`0x2976` 之外，宝箱领取没有别的道具同步帧需求：`PushItems` 已经按
  「新堆 0x2975 / 已有堆 0x2976」分开（M16 切片 3 的结论）。

### 7. 环境

`data/pkq.db` 被写过：角色 `vsh11106` 多了 tab 2 的 21 只精灵（现在 22 只，星 5 级 1），
`pokedex_claim = (1,1003)`，奖励已进背包（钻石 +2000、金币 +2000 万、15814 ×1）。
备份 `/tmp/pkq.db.bak_before_pokedex`（v26、只有 5020）。客户端冷启动后停在主城，
会话活着。新增工具 `tools/frida_pokedex_claim.py`。

---

## 2026-11-12 M20 批 3 宝典切片 1：八 tab 的已收集行 + 83 条收集任务 + 领取（schema v28）

**范围**：`PM_GerHandBookManager` 的三对命令（0x5AA1→0x5AA3、0x5AA7→0x5AA9、
0x5AAA→0x5AAB），加上宝典窗口的真机闭环。余下七条（排行/详情红点/排行奖励/
闪光能力/限时两页）留给批 3 的下一刀，清单在 `M20_GERBOOK.md` §4.1。

### 1. 先解帧（`proto_extract.py` + readable）

| 命令 | 载荷 | 应答 |
|---|---|---|
| `cs_gerBook_info` 0x5AA1 | `u8 type, u8 1` | **0x5AA3**（不是 0x5AA2） |
| `cs_gerBook_task` 0x5AA7 | 空 | **0x5AA9** |
| `cs_gerBook_commitTask` 0x5AAA | `u16 taskId` | **0x5AAB** |

`sc_gerBook_info @0x13d191c` 的读序列被 `proto_extract.py` 完整列出来：
`u8, u16, (u32,u16,u32,u16,u8)×n, u8, u16, u8` —— 和手工读的
`type / n / 行 / firstEntry / m / m×u8` 一致。**只有 `type > 1` 才解析**
（`if (1 < local_c)`），所以「普通图册」那一档服务端没有帧可发。

`sc_gerBook_task @0x13d1650` 每行是 `u16 taskId/u16 finish/u16 target/u8 claimed`
+ `p_reward_info2`（`PM_RewardInfo::Read @0x1287800`：五个 u32 计数器 + 道具行
7 字节 + 精灵行 3×u16）——服务端已经有 `WriteRewardInfo` 写这一段，直接复用。

### 2. 关键认知：格子不是服务端下发的

`PM_GerHandBookManager::initConfig @0x13cdf94` 把 `xml/ger_handbook` 的 **797 行**
全部建成 `PM_GerHandBookGerData`，按 `label_id` 分到八个 CCArray（`+0x18+8*(label-2)`、
label 1 → `+0x108`、label 8 → `+0x110`）。八个 tab 按钮依次传
`2,3,4,5,6,7,0x47,0x48`（`onButtonClick1..8`）。

所以 0x5AA3 只需要回答「拥有哪些 (gerId, rank)」，客户端用
`getGerInfo(gerId, label_id, rank)` 按 `(gerId, rank)` 匹配它的表格子。
本服务端只有基础形态，因此每只精灵一行 `rank = 0`。`obtainTime`/`source`/`red`
都是「本服务端没有的概念」，恒 0 / 30 / 0（`M20_GERBOOK.md` §4.3）。

### 3. 表

- `xml/ger_handbook` 797 行 / 243 个 ger_id（rank 0 的有 242 行，无重复）：
  `label_id` 分布 1→160、2→72、3→90、4→108、5→90、6→60、7→112、8→105；
  rank 阶梯 label 1–7 是 0/10/20(/30)，label 8（Mega）是 0/4/7/10/13。
- `xml/ger_handbook_task` 83 行 / 12 个 `task_type`，**没有奖励列**。奖励是本服务端
  模型：`sum_max×5000` 金币 + `sum_max×10` 钻石。真机截图（`收藏奖励` 页）里
  「90.00千 / 180」= 1101 的 18 单位，模型与渲染一致。

### 4. 真机（第一次「原 UI 闭环」）

- 主城底栏 `(241,1938)` → 日志 `cmd=0x5aa1 in=2B` + `cmd=0x5ab6`（限时 tab 的零值桩）；
- 默认 2 星 tab：`已收集 0/72`；
- 点 `4星` → `已收集 8/108`，彩色三只带名字（水灵 / 含羞苞 / 水伊布），其余剪影；
- 点 `收藏奖励` → `cmd=0x5aa7 out=2575B`，第一张「累计收集18只2星… 0/18」，
  奖励 90.00千 金币 + 180 钻石、`未完成` 印章；
- 角色补到 30 只 5 星精灵后 1401 排到第一、显示 `30/30` + `领取`；点它 →
  `cmd=0x5aaa in=2B -> out=27B`、日志
  `gerbook claim role=1 task=1401 finish=30 ok gold=150000 diamond=300`、
  推送 `0x277d/0x277f/0x27c3`、顶栏 `42.61百万 → 42.76百万` / `22382 → 22682`；
- 再进 `收藏奖励`（重发 0x5AA7）→ 那一行离开「可领取」组（`claimed=1` 来自服务端）。

**两个客户端侧观感（不是服务端能修的）**：领取成功不弹「获得」窗
（`covertoRewardValueArray` 对只有计数器的 `p_reward_info2` 转不出
`RewardTempleteValue`，静默返回）；当前页不刷新（`PM_LayerGerHandBookReward`
没有 `onServerMsgRecv`，要重新点一次「收藏奖励」）。

### 5. 三个踩过的坑

1. **`SaveRole` 会重写 `ger` 表**：服务端在跑的时候往库里插精灵，下一次自动存档
   就没了（本轮先插后起服 → 任务进度一直 22）。正确顺序：`pkill` 服务端 → 插行 → 起服。
2. **宝典应答号不是「请求+1」**：0x5AA1→0x5AA3（+2）、0x5AAA→0x5AAB（+1）。不改
   `ResponseCommandFor` 的话客户端 `onServerMsgRecv` 认不出来，帧静默丢弃。
3. **frida 调 cocos 函数必须在 GL 线程**：第一版 `setTimeout` 里读 `CCArray::count`
   直接把客户端打成 `Fatal signal 7 (SIGBUS, BUS_ADRALN)`。改成
   `drawScene` 的 `onEnter` 里按帧计数（第 1 帧发、第 90 帧读）后稳定。

### 6. 基线

`--self-test` + `ctest 1/1` + `vertical_slice` **175 ×2**（同一 db 两个账号）+
`persistence_check` **147**（新增 phase 36）。新增断言：vs 27（八 tab 的 0x5AA3）、
27b（83 行 + 奖励模型）、27c（拒绝未完成/未知）；pc phase 36（补精灵 → 领取成功 →
钱进账 → 重启后仍是已领取）。

---

## 批 3 切片 2：跨服排行 `cs_gerBook_rank` 0x5AA4 → `sc_gerBook_rank` 0x5AA6（2026-11-12）

**这一节的目标是「不要猜帧」。** 上一轮把面板的八个 tab 和 83 条收集任务点亮了，
右侧四个入口里的「跨服排行」还是零值桩（`generated_handlers.cpp` 回空体），
点开之后客户端拿到一帧全 0 的数据 —— 本轮把它做成真排行页。

### 1. 布局：先 `proto_extract`，再读两处反编译

```bash
python3 server/tools/proto_extract.py --code reverse/code --cmd 0x5AA4
# cmd 23204 = 0x5AA4, writer PM_GerHandBookManager::cs_gerBook_rank, payload ["u8"],
# expects 23206 = 0x5AA6, callers onRankClicked / onRankClicked / onButtonClick1/2
```

`sc_gerBook_rank @0x13ce554`（`PM_GerHandBookManager`）的读序是权威：

```
u8 page -> manager+0x144（getRankPage）
row -> manager+0x58（getOwnerRank，常驻对象，构造时就 new 好了，读不会空指针）
u16 n -> manager+0xc0（getRankArray，先 removeAllObjects）+ n 行
row = { u16 rank, string name, u32, u16, u32, u16, u32, u16, u8 }
```

行本身是两层对象：外层 `PM_GerHandBookGerRank`（`operator_new(0x38)`，vtable
`0x2a290d0`）`+0x18 rank / +0x20 name / +0x28 u32 / +0x2c u16 / +0x30 -> 内层`，
内层（`operator_new(0x28)`，vtable `0x2a29080`）`+0x18 u32 / +0x1c u16 / +0x20 u32 /
+0x24 u16 / +0x26 u8`。

### 2. 语义：`setInfo1` 的两条格式串把字段分开了

`PM_NodeGerHandBookRankUint::setInfo1 @0x1b3b268` 是唯一读这些偏移的渲染函数：

```
setRankInfo(this, *(u16*)(row+0x18))                     // 1/2/3 -> 奖牌图，0 -> 无排名
label+0x1f8 = CCString::createWithFormat("[%d区]", *(u32*)(row+0x28))
label+0x1e0 = setString(*(char**)(row+0x20))             // 名字（std::string）
label+0x1d8 = CCString::createWithFormat("%d", *(u16*)(row+0x2c))
inner = *(void**)(row+0x30)
getGerTempleteByID(inner+0x18) 为 0 -> 隐藏整块精灵卡（不会崩）
setMonsterCardDetailByTid(inner+0x18, inner+0x1c, ...)   // 展示精灵 + 形态
inner+0x20 == 0 ? 固定串 : getDataTimeByUnixStamp(...)
```

rodata 查两级就能确认两个格式串：`0x2495e80 = "[%d区]"`、`0x24d6800 = "还未捕捉"`、
`0x24d67f0 = "无排名"`（地址是 Ghidra 地址，减 `0x100000` 才是文件 vaddr）：

| 字段 | 结论 |
|---|---|
| `+0x28` u32 | **区服**（`[%d区]`），不是分数 |
| `+0x2c` u16 | **已完成数量**（`%d`），表头就是「已完成数量」 |
| 内层 `+0x18` u32 | gerId（渲染时只取低 16 位，`SUB21`） |
| 内层 `+0x1c` u16 | 形态 rank |
| 内层 `+0x20` u32 | 获得时间；0 → `还未捕捉` |
| 内层 `+0x24`/`+0x26` | cross-server 行不读，只有限时行（`setinfo2`）用 |

### 3. 翻页：`onServerMsgRecv` 必须单独反编译一次

`PM_LayerGerHandBookRank::onServerMsgRecv` 在 `readable/` 里被 8 字节的 thunk
覆盖了（两个重载写同一个文件名，索引时后写的赢）。用一次性脚本按地址反编译：

```bash
# ghidra-scripts/DecompileOne.java 是这一步新增的一次性工具（按地址反编译单函数）
export JAVA_HOME=/opt/homebrew/opt/openjdk@21/libexec/openjdk.jdk/Contents/Home
~/tools/ghidra_12.1.4_PUBLIC/support/analyzeHeadless reverse/ghidra libgame \
  -process -noanalysis -scriptPath ghidra-scripts \
  -postScript DecompileOne.java 016a4d48
```

它先 `SkipUINT16 / SkipUINT8 / ReadUINT16` 拿到 cmd，再按 `0x5aa6 / 0x5ab1 / 0x5abb /
0x5abd` 分支；0x5aa6 分支只做两件事：`this+0x230 = getRankPage()`，
`getIsNextRankPageSuccess() == 0` 就 `TK_Message::showMessage`。所以**翻页判据只有
manager+0x141**，而它只在 `sc_gerBook_rank` 里被写：`n == 0 && page != 1` 清 0，
其余（含空的第一页）置 1。失败时数组和 `+0x144` 都不动 —— 翻过头不会清屏。

### 4. 服务端模型

- 排行值 = 拥有的 `(ger_id, rank 0)` `xml/ger_handbook` 行数（和八 tab 的
  「已收集 N/M」同一集合，多副本算一次）。
- 名单 = `World::roles_`（本进程在线过的角色）；没有加表。
- 排序 score 降序 + role_id 升序；自己那行永远下发（页外也给）；页大小 10。
- 展示精灵 = 该角色图册行 id 最小的 gerId（确定性）。

### 5. 证据

协议级（`tools/vertical_slice.py` 27d，两条断言）：

- page 1：`page == 1`、`rank` 连续 1..n、`n <= 10`；自己的 `score == 1`、
  `gerId == 5020`、`zone == 1`、`form == 0`；自己在页内时列表那条与它一致，页外时
  列表里不应出现它；
- page 2：page 1 未满 10 行 → `count == 0`；满 10 行 → `rank 11..` 的续页
  （第 4 次跑同一 db 实测 `page=2 rows=[rank 11, rank 12]`）。

真机（20:30 冷启动的 HEAD 二进制，`data/pkq.db`）：

- 宝典 `(241,1938)` → 跨服排行 `(103,755)`：日志
  `[world] gerbook rank role=1 page=1 rows=1/1 self=1 score=22`、
  `cmd=0x5aa4 in=1B -> out=65B`；面板：金牌 `vsh11106` / `[1区]` / `22` / 走路草卡，
  底部常驻自己那行；
- 右翻页 `(928,1771)`：`page=2 rows=0/1`、`out=34B`，屏幕中央绿字 **`最后一页了`**；
- 另开一条会话登 `guest`（`0x2711` 后挂着不断开）再重开面板：`rows=2/2`，
  列表两行（金牌 vsh11106 22 走路草 / 银牌 guest 1 妙蛙种子）。

基线：`--self-test` + `ctest 1/1` + `vertical_slice` **177 ×2** +
`persistence_check` **147**（跨服排行不落库，没有新阶段）。

### 6. 坑

1. `roles_` 只在服务重启时清空：`vertical_slice` 建的测试号会一直留在榜上，
   真机想看到干净的单行榜要先重启服务端。
2. `readable/` 里同名重载会互相覆盖（`onServerMsgRecv` 只剩 thunk）——
   遇到「头部注释的 size 和函数体不符」就用按地址反编译，别信索引后的文件。
3. 排行榜的「最近收集精灵」时间是 0，所以那格永远是 `还未捕捉`（客户端固定串）；
   精灵卡与名字是对的，要修得先给 `ger` 加 `created_at`。

---

## 批 3 切片 3：限时季 + 限时榜 + 两张奖励榜（2026-11-12）

目标是「排行窗口四个页签全亮」。关键发现：**能不能看到「限时」两个页签，不取决于
限时榜的帧，而取决于 0x5AB7 给的时间窗**——客户端 `isOpenLimitRank()` 就是
`start < serverTime < end`，假的时候 `setItemState`/`updateMenustate` 只摆 2 个页签。

### 1. 三帧的读序（全部来自反编译，`proto_extract` 先确认号）

```bash
python3 server/tools/proto_extract.py --code reverse/code --cmd 0x5AB6
# 23222 -> expects 23223 (+1)，空体，调用点 PM_GerHandBookInterface::onEntryClicked
#                             与 TK_SceneLoading::initDataOnFrame（加载时就发）
python3 server/tools/proto_extract.py --code reverse/code --cmd 0x5AB8
# 23224 -> expects 23227 (+3!)，{u8 page}，调用点 onLimitRankClicked / 节点入口 / 两个翻页
```

`sc_gerBook_timeLimitInfo @0x13cf630`：`u32 -> +0x14c`、`u32 -> +0x150`、
`string -> +0x158`。三个字段唯一消费者是 `isOpenLimitRank @0x13d0e70`。

`sc_gerBook_timeLimitRank @0x13cf7a8`：`u8 page` + 自己那一行 + `u16 n` + n 行，
行是 `{u16 rank, string name, u32 zone, u16 owned, u16 total, u16 m, m × 22 字节}`，
22 字节 = `{u8 nameType, u32 gerId, u16 form, u32 time, u16, u16, u16}`。
标志位在 manager+0x164，页号 +0x160，与 0x5AA6 完全同构。

`sc_gerBook_rankReward @0x13cefd0` / `sc_gerBook_limitRankReward @0x13cf9b0`：
`u16 n` + `n × {u16 from, u16 to, PM_RewardInfo::Read}`。**M20 §4.1 之前写的
「`u16,u16,u16`」是错的**，实际每行带一整份奖励信息。

### 2. 客户端渲染（谁读哪个字段）

- `PM_NodeGerHandBookRankUint::setinfo2 @0x1b3b460`：`[%d区]`、`"%d/%d"`（owned/total）、
  每个列表元素 → `PM_NodeHandBookIcon::create(nameType, gerId, form, owned, total, true)`；
  `PM_NodeHandBookIcon::init @0x16a79b4` 的 6 个参数就是从这 22 字节里来的
  （gerId 存 `+0x210`、form 存 `+0x200`）。
- `PM_LayerGerHandBookRank::onResetWnd @0x16a55b4`：type 2/3（两个限时页签）才把那对
  日期/描述标签填上——`getDataTimeByUnixStamp(start)~getDataTimeByUnixStamp(end)` 与
  `gettimeLimitDes()`；不在这两个 type 时把它们 `setString("")`。
- `PM_NodeGerHandBookRewardRank::onResetWnd @0x1b3c5ec`：`"No.%d~No.%d"`；
  `initView @0x1b3c3e4` 用 `PM_RewardInfo::covertoRewardValueArray` 画图标。
  **`covertoRewardValueArray` 会把非零计数器转成带内置道具 id 的条目**
  （角色经验 0x4E25 / 徽章 0x4E26 / 金币 0x4E27 …），所以只写计数器就能出金币/钻石图标，
  不需要 `pItemView` 行 —— 这解释了上一轮「领取成功不弹窗」是 `showMessageDetail`
  那一侧的差别，而不是这里没有图标。

### 3. 服务端模型

- **窗口** = 本地周（`LocalWeekWindow`：周一 00:00:00 → +7d-1s）；`des` 一句话说规则。
- **限时池** = 整个图册（797 行），分子是拥有的 `(ger_id, rank 0)` 行数：`xml/ger_handbook`
  只有 `id/ger_id/rank/normal_id/label_id/spine_file/ger_name_type` 七列，没有任何
  活动/轮换列，客户端也不下发池子，所以「哪些行属于本次活动」是服务端自己的定义。
- **奖励榜** = 服务端自己的 4 段位表（总榜 1/2-3/4-10/11-50，限时 1/2-5/6-20/21-100）；
  格子没有 click selector，所以是纯预览，没有领取命令要实现。
- 排行聚合抽成共用件：`GerBookRankOf`（拥有行集合，按 id 升序）、
  `SortGerBookRank`（score 降序 + role_id 升序）、`SelfGerBookRankRow`，0x5AA6 与 0x5ABB
  共用，避免两套排序漂移。

### 4. 证据

协议级（`tools/vertical_slice.py` 27e/27f/27g）：

- `0x5AB7`：`start < now < end`、跨度 `7*86400-1`、`des` 非空、帧读满；
- `0x5ABB`：page 1 排名连续、自己 `owned == 1`/`total == 797`/
  `icons == [(0, 5020, 0, 0, 0, 1, 1)]`、每行 `owned == len(icons)`；page 2 空页；
- `0x5AB1`/`0x5ABD`：各 4 段，`from <= to`、区间递增且从 1 开始、每段有非零奖励、
  两张表内容不同。

真机（21:52 冷启动的 HEAD 二进制，`data/pkq.db`）：

| 动作 | 日志 | 屏幕 |
|---|---|---|
| 加载 | `cmd=0x5ab6 in=0B -> out=74B` | — |
| 开排行 | — | **四个页签**：收藏总榜单 / 总榜周奖励 / 限时收藏 / 限时奖励预览 |
| 限时收藏 | `cmd=0x5ab8 in=1B -> out=795B` | 金牌 `vsh11106` `[1区]` `22/797` + 精灵条（每格 `1/1`）+ 日期 `2026-11-9 00:00:00~2026-11-15 23:59:59` + 描述 |
| 右翻页 | `page=2 rows=0/1` | 弹 `最后一页了`，列表不清空 |
| 总榜周奖励 | `cmd=0x5aaf out=114B` | 金银铜 + `金币*100.00千 / 钻石*500` … `No.11~No.50` |
| 限时奖励预览 | `cmd=0x5abc out=114B` | `200.00千 / 1000` … `No.21~No.100` |

基线：`--self-test` + `ctest 1/1` + `vertical_slice` **181 ×2** + `persistence_check` **147**。

### 5. 坑

1. **模拟器会自己死两次**：本轮 m5_launch 卡在 `adb wait-for-device` 15 分钟（qemu 已消失，
   只是没报错）；重启模拟器后第一次 m5_launch 只到 `TK_SceneLoginBackground`，
   补跑 `CREATE_ARG=1 ~/pkq-venv/bin/python -u tools/frida_loading_trace2.py` 才进主城。
   **「M5 FAIL」先看 logcat 有没有 `TK_SceneLoginBackground::enterVersionLayer`**，
   有就是 loading 注入没成，重跑那个脚本即可，不用重装。
2. **限时页签的数量是 0x5AB7 的副作用**：只做 0x5ABB 不做 0x5AB7，页签根本不出现；
   反之只做 0x5AB7 也能看到两个限时页签（内容为空）。调试时按这个顺序切分问题。
3. **奖励格没有 click selector**：`PM_NodeGerHandBookRewardRank::onResolveCCBCCControlSelector`
   的函数体就是一句 `return;`（不返回任何 selector），menu-item 那个文件只剩一个 thunk，
   所以「排行奖励」在这个客户端里本来就不能领，别再找领取命令。

---

## 批 3 切片 4（宝典收尾）：闪光能力 0x5AB2 → 0x5AB4（2026-11-12）

这是四个右侧入口里最后一个空页。它比预想的简单：表和客户端都不带「每级数值」，
数值完全是服务端的自由，客户端只负责把 (等级, 当前值, 下一级值, 拥有数) 拼成四行中文。

### 1. 帧（`sc_gerBook_ability @0x13cf3d4`，288 字节）

```bash
python3 server/tools/proto_extract.py --code reverse/code --cmd 0x5AB2
# 23218 -> expects 23220 (+2)，空体，唯一调用点 PM_LayerGerHandBookMain::onFlashAbilityClick
```

`u16 n` 然后每行 **10 字节**，读序直接进 `PM_GerHandBookAbility`：

| 读 | 偏移 | 语义 |
|---|---|---|
| ReadUINT8 | +0x19 | 系别 id（`getFlashAbilityData` 拿它和选中的徽章号 1..8 比） |
| ReadUINT8 | +0x18 | 客户端无任何读路径（`sc_..._lv_up` 也写它，但没人读） |
| ReadUINT8 | +0x1a | 当前值类型：1 = 百分比、2 = 整数 |
| ReadUINT16 | +0x1c | 当前值 |
| ReadUINT8 | +0x1e | 等级（0 → 「当前未激活闪光能力！」） |
| ReadUINT8 | +0x1f | 下一级类型 |
| ReadUINT16 | +0x20 | 下一级的值（**0 → 客户端走「满级」分支**） |
| ReadUINT8 | +0x22 | 已拥有数，和下一级模板的 `+0x24` 拼 `%d/%d` |

`PM_LayerGerHandBookFlash::init @0x169f9xx` 写死 `selectType = 5`（飞行系），
点徽章只是 `postNotification("GER_SLECTCHAGE", tag)` → 层自己 `setSelectType` 后重跑
`setInfo`+`onResetIcon`+`updateEnchatNode`：**切徽章不发包**，所以 8 行必须一次发齐。

### 2. 表格

`xml/ger_handbook_flash`：CR 分隔的 TSV，三行表头，52 行数据，6 列
`id / department_id / department_name / level / exp_max / effect_des`
（`exp_max` 的中文名是「等级数量下限」）。8 个系别与门槛：

| 系别 | 等级门槛 | 描述 |
|---|---|---|
| 1 水系 | 2,4,6,…,16（8 级） | 飞机装备CD时间减少 |
| 2 炎系 | 1,3,…,13（7 级） | （空） |
| 3 草系 | 2,4,…,14（7 级） | 战役副本中金币加成 |
| 4 电系 | 1,3,…,11（6 级） | （空） |
| 5 飞行系 | 2,4,…,10（5 级） | 战役副本中经验加成 |
| 6 格斗系 | 2,4,…,12（6 级） | 提升精灵乐园原捕捉概率的 |
| 7 超能系 | 2,4,…,10（5 级） | （空） |
| 8 岩石系 | 1,3,…,17（9 级） | （空/乱码一行） |

**系别 = `general.enchantType`**（0 = 训练师等非精灵）。验证过的对应：蚊香蝌蚪 1 /
小火龙 2 / 妙蛙种子 3 / 皮卡丘 4 / 波波 5 / 迷唇娃 7 / 腕力 8。

### 3. 服务端模型

- 计数 = 该系别已拥有的 `(ger_id, rank 0)` 图册行数（与八 tab、两个排行榜同一集合）。
- 等级 = `门槛 <= 计数` 的最高级，0 表示未激活。
- 数值 = `等级 × 100`（客户端 `%.1f%%` 打印成 `L.0%`），满级时 `nextValue = 0`。
- 8 行全发；没有 `page`/自报行，也没有落库（等级是现算的）。

### 4. 证据

协议级（`vertical_slice` 27h）：8 行 dept 正好 1..8、`value == level*100`、
`nextValue ∈ {0, (level+1)*100}`、`Σ progress == 27d 自己那行的 score`、
起始精灵让草系那行是 `level 0 / progress 1`。

真机（角色 1，score 22）：

```
[world] gerbook ability role=1 depts=8 1:2/4 2:1/2 3:3/6 4:1/1 5:0/1 6:1/2 7:1/3 8:2/3
[net] session 1 cmd=0x5ab2 in=0B -> out=82B          # 2 + 8*10
```

`cmd=0x5ab2 -> 自动化断言` 一致：直接查库按 `enchantType` 分组就是 4/2/6/1/1/2/3/3。
屏幕上三帧分别验到：

| 徽章 | 屏幕 |
|---|---|
| 飞行系（默认） | `1/2` 只；**当前 未激活闪光能力！**；下一级 `战役副本中经验加成1.0%`；`0级` |
| 水系 | `4/6` 只；当前 `飞机装备CD时间减少2.0%`；下一级 `…3.0%`；`2级` |
| 超能系 | `3/4` 只；当前 `1.0%`；下一级 `2.0%`；`1级` |

基线：build / self-test / ctest 1/1 / `vertical_slice` **182 ×2** / `persistence_check` **147**。

### 5. 坑

1. **`SerBuffer::WriteBytes` 是 u16 长度前缀的 string writer**，不是裸拼接：本轮先用
   `SerBuffer body; ... out->WriteBytes(body.data())` 拼了 8 行，帧里多出一个 `0x0050`，
   客户端把 `0x0050` 当成第一行的系别号。已给 `ser_buffer.hpp` 补注释；拼结构体逐字段
   `WriteU8/WriteU16` 即可。
2. **徽章圆环会转**：每次选择后当前系别都移到正下方大圆，其余七个换位，所以真机坐标
   不可复用；要验某个系别就按「当前显示的名字」点。
3. **`cs_gerBook_ability_lv_up` 0x5AB5 不存在请求侧**：`proto_extract` 在客户端里找不到
   任何发它的 writer，它只能由服务端主动推；而本服等级是现算的（无历史可比），
   所以没实现推送。

---

## 批 4 前置：模块宿主（2026-11-12）

目标是让「加一屏」变成加一个 JSON。`frida_dev_panel.py`（批 -1）每次都要改 JS，
20–25 个自建模块不可能那样堆。

### 1. 交付物

- `tools/frida_module_host.py`：宿主。读 `tools/modules/<name>.json` → 建面板
  （标题 + 最多 4 键一行 + 6 行滚页输出）→ 浮动入口键 `(545,900)` 收起/展开 →
  回包按 spec 解码上屏。native 管道（`drawScene`、`CCMenuItemLabel::create(NULL,NULL)`
  + hook `activate`、自拼帧、peek `SerBuffer`）逐行沿用 §9 验证过的版本。
- `tools/modules/{mail,task,dex,home}.json`：前三个是老面板的三个命令改成数据，
  `home` 是新模块（服务端还是零值桩）。

### 2. 规格要点

- `buttons[].payload` 是**十六进制字节串**，宿主逐字节 `SerBuffer::WriteUINT8`：
  线路是大端，字节串既精确又通用（u32 拆两个 u16、字符串自己补 u16 长度前缀）。
- `replies[].handler` 是客户端处理函数的 runtime offset（Ghidra vaddr − 0x100000），
  在那儿 peek `this.context.x1` 的 payload。
- `decode` 是游标：`u8/u16/u32/string` + `skip` + `repeat`（`count` 可为字段名）。
  没写 `decode` 就按大端 u16 打一串数字。
- `--press` 收**按钮上写的字**（`[ info ]` → `info`；`entry` = 浮动键）：宿主从 JS 读回
  每个按钮的设计坐标再换算设备坐标，所以模块换布局不用改坐标表。

### 3. 证据

```
mail  <mail_unread 7B 00 05 04 00 00 00 00 [5,1024,0]>          ← 与 CLIENT_HARNESS §9.1 逐字节一致
task  <task_info ... [0,76,0,40019,...]>                        ← 76 条每日任务 / 40019
dex   <pokedex_info 30B 00 02 00 00 03 e9 ... [2,0,1001,0,22]>  ← 箱子 1001 收 22
home  <home_info 19B 00×19 stage=0 id=0 level=0 exp=0 energy=0 next=0>
      + 服务端 [cs_home_info] (no params)
```

`--press entry,entry,info` 走完「收起 → 展开 → 发命令」；`--remove` 报 `removed 5`，
pid 不变、`logcat` 里 `FATAL|signal 11` 计数 0。

### 4. 坑（三个，都是本轮新踩的）

1. `sharedDir` 从 §9 抄过来时写成了 `base.add(0x1f35100)`（NativePointer 而不是
   NativeFunction），报错是 `not a function`，堆栈指向 `sharedDir().add(0xb0)`，
   看起来像场景树坏了。
2. 入口键必须在 `buildPanel` **之后**建：建面板时会重置 `items/places` 记账，
   先建入口键会被抹掉（`--press entry` 报「没有这个按钮」）。
3. 关闭面板只能清 `TAGS[0..7]`（面板 + 按钮行），入口键在 `TAGS[8]`；而且要显式
   保留 `items['__entry__']`，否则收起后点不回来。

---

## 批 4 模块 1：家园主城（2026-11-13）

自建面板的第一个真模块：从 `home.json` 空骨架（零值桩）变成「有等级、能升级、重启还在」。

### 1. 反编译要点

```bash
python3 server/tools/proto_extract.py --code reverse/code --cmd 0x5141
# 20801 -> 20802 (+1)，空体；调用点是 TK_SceneLoading::initDataOnFrame（加载就发）
```

`sc_home_info @0x13f5378` = `u8 stage` + `u16 n` + n×`{u32 服务端建筑id, u32 cur, u32 max}`
+ `u32 needDountyWinRate`。**关键陷阱**：客户端是「读 type → 在本地数组找同 type → 找到了才
继续读 cur/max」，所以发一个客户端不认识的 type 会让整帧错位。

服务端 id ↔ 客户端 id 是 `getLocalBuildTypeByServerBuildType` 里的 8 项 rodata 表
（Ghidra 地址 − imageBase 0x100000 = 文件偏移，直接 dump）：

| 服务端 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|
| 客户端 | 713 | 805 | 716 | 804 | 801 | 109 | 103 | 708 |
| 名字 | 任务大厅 | 种植园 | 魔藤 | 行政大厅 | 扭蛋 | 商店 | 合成炉 | 时空要塞 |

`xml/buildings_up_level` 每座 20 级（每级一张图标，所以**等级上限必须按表的行数**，
不能自定），`maxLevel` 就是这么算的。

`sc_home_build @0x13f5bf8` = `u8 result`；**只有 result==1 才跟 `u16 n` + 变更行**，
其它值客户端只弹自己的提示。所以只需要回被改的那一座。

### 2. 服务端

- schema **v29**：`homeland(role_id PK, stage, win_rate)` +
  `homeland_build(role_id, build_type, level, PK(role_id,build_type))`；没有行 = 0 级。
- 存档跟着 `SaveRole` 的同一个事务（`homeland_dirty`）。
- 价格是**本服自己的阶梯**：`5000 × (当前等级+1)` 金币（客户端价格表不复刻）；
  结果码 1 成功 / 2 金币不足 / 3 已满级。
- `stage` 固定 1（客户端拿它当自己表格的下标，`getNowState()` = `array[stage-1]`）。

### 3. 证据

协议级：28a（8 行、type 1..8、max 20）/ 28b（连升两级，5000 与 10000 金币）/
28c（再查 info 一致）；`vertical_slice` **185**、`persistence_check` **150**。

持久化 phase 37：停服时 SQL 种 `homeland(stage 3, win_rate 42)` + `homeland_build(1→2, 4→7)`，
起服后 0x5142 原样读回；`0x5143 type=4` 升到 8 级、查库、SIGKILL 重启后再读仍是 8。

真机：

```
[net] cmd=0x5141 in=0B -> out=103B                    ← 加载时就发
<home_info 103B 01 00 08 … stage=1 count=8 type=1 level=0 max=20 … winRate=0>
<home_build 15B 01 00 01 00 00 00 04 00 00 00 01 00 00 00 14 result=1>
[world] home build role=1 type=4 level=1/20 cost=5000 gold=42759615
主城：商店 LV.0 → LV.1（重开客户端后），扭蛋仍 LV.0
```

### 4. 坑与取舍

1. **`WriteBytes` 又踩了一次**（同 M20 切片 4）：它写的是 u16 长度前缀的 string，
   不是裸字节；`u16 count + 行` 的帧必须先收集再逐行写。
2. **`--fire` 不能在 rpc 里渲染**：frida 的 JS 线程调 `labelSet` 直接
   `abort was called`；宿主改成 `pushDeferred`，由回包 hook（客户端线程）一起渲染。
3. **`SCHEMA_VERSION` 常量要跟着改**：`persistence_check.py` 里有两处断言写死版本号，
   忘了改会连累签到那两条（症状是「dsign 奖励多了一个字段」，其实是版本号对不上）。
4. 家园的**加成不生效**（`desc1/desc2` 的攻击/金币/扭蛋暴击没有接进战斗与掉落），
   商店等级也没接进商品价格——都记在 `M21_HOMELAND.md` §4。

---

## 2026-11-13 批 4 模块 2：家园种植（0x4eed 家族）

### 反编译：机器行的字段顺序是「vtable 槽」给的，不是猜的

`PM_HomeSteadMachine::read @0x13f8b90` 只有 72 字节，内容就是
`ReadUINT8(this+0x18)` + 调 vtable+0x48。要拿那一槽的实现，得读 `.rela.dyn`：

```python
# 文件里 .data 的 vtable 全是 0（RELATIVE 重定位），必须捞 addend
rela = secs['.rela.dyn']
for i in range(rela['size'] // 24):
    r_offset, r_info, r_addend = unpack('<QQq', f, rela['off'] + i*24)
    if 0x2a2d240 <= r_offset < 0x2a2d2a0:      # PTR_copyWithZone_02a2d240 = 机器 vtable
        print(hex(r_offset - 0x2a2d240), hex(r_addend + 0x100000))   # Ghidra 地址
```

槽 +0x48 → `0x13f8bd8` = `PM_HomeSteadMachine::update`，读序 =
`u16 seedItemID, u32 endSecond, u32 harvest, u32 addEnergy, u32 addEnergyStop,
u8 productTimes, u32 startSecond`。**一机器 24 字节**（read 的 `u8 number` + 7 个字段）。

顺带纠正两个猜错的地方：

- `getSeedItemID`(+0x1a) / `getEndSecond`(+0x1c) / `getStartSecond`(+0x20) 这些 getter
  的偏移和 read 的顺序**不是**同一个顺序（`startSecond` 在 read 里是最后一个）；
- `getNumber`/`getProductTimes` 是 8 字节的裸 thunk，反编译没有函数体，
  别因为「grep 不到」就以为字段不存在。

### 回复是「单行」，不是列表

`PM_LayerHomeLandMain::updateMachineWithSerBuffer @0x16f7314`（156 字节）里
`operator_new(0x38)` 只造**一台**机器，`read` 一次就返回机器号，没有循环。
所以 0x4ef8 / 0x4ef6 / 0x4ef4 都是 24 字节，实测：

```
seed  0x4ef8 24 017535 6af5f2f6 00002799 00000000 00000000 01 6af5f27e
uproot 0x4ef4 24 01 0000 00000000 00000000 00000000 00000000 00 00000000
```

### 0x4eee 是「场景作用域」的

提取工具报 `{"missing": "0x4eee"}`，一开始以为是工具漏了，其实是**真的**：
`PM_HomeLandInterface::onServerMsgRecv @0x13f1978` 的 switch 里只有 mating / unlock /
log / uproot / mating_to_friend；0x4eee 是在构造 `PM_HomeLandInterface @0x13f0068` 时
`registerResponseObject(0x4eee, this + 0x80)` 挂到 vtable 槽上的，槽的实现是
`sc_homestead_get_info @0x13f02fc`。

真机验证时踩到这一点：主城按 `[ info ]`，服务端日志有
`[net] session 13 cmd=0x4eed in=0B -> out=185B`，但客户端里 hook
`0x13f02fc` 一次都不响（hook 别的 addr 能响）——因为家园场景没创建。
于是这一轮的设备验证只到「回包正确 + 客户端不报错」，渲染留给下次进家园。

### 服务端口径

- 成熟时长 `kHomeSeedRipeSeconds = 120`：`xml/homeland` 的 `ripeTime` 全表 0
  （真实成长期挂在种子道具上，`xml/item` 里没有直接字段），所以只能是服务端取值；
- 产量：取 `Products` 里 `level <= 角色等级` 的最高行的 `basecoin`/`basereputation`，
  低于 25 级取第一行（表从 25 级开始，而 `HomeLand level="25"` 就是功能的开启等级）；
- 拒绝时把**当前那一行**原样回一遍：这三个动作没有 `sc_homestead_error`，
  客户端 `updateMachineData` 按机器号就地合并，回同一行 = 「状态没变」；
- 收获的奖励尾巴（`PM_RewardView::readRewardTemplateValue`）不发：客户端那段第一件事是
  `ReadUINT8`，读不到就 `goto` 返回，所以弹窗不出现，而金币/徽章已经在服务端结算。

### 基线

```
build ✓  self-test ✓  ctest ✓
vertical_slice 191 ×2   persistence_check 153   schema v30
```

### 本轮的三个环境坑（都花过时间）

1. **`fake_dns.py` 必须带 `15353` 参数**：`restart_env.sh` 把设备 53 端口 DNAT 到
   `10.0.2.2:15353`，脚本默认绑 5353 → 设备 DNS 全挂 → 客户端卡在 logo（`M5 FAIL
   (error get=0)`）；
2. **服务端要带 `--http-ports 80,11010,12380 --advertise-ip 127.0.0.1`**：手动
   `--port 12381` 起的话 SDK 的 HTTP 握手失败，客户端同样卡 splash，日志里只有
   `Client connect OK ! IP: 127.0.0.1:12380`；
3. **QuickSDK 红包弹窗会吃掉 taps**：点「立即领取」会打开本地 stub 网页
   （`PKQ / local user center stub`），之后 BACK 也关不掉那一半白屏；自建面板在这种
   状态下点按钮仍然有效（面板自己接管触摸），所以发帧能验、点 UI 不能验。

---

## 2026-11-13 批 4 模块 3：龙穴（`PM_DragonManager` 0x3a0f / 0x3a11）

规格 `M23_DRAGON.md`。这一轮把「第三个自建模块」做完，目标是验证「加一屏 = 加一个
`tools/modules/*.json` + 一组 handler」，不碰宿主逻辑。

### 反编译定死的两帧

| 命令 | 解析方 | 体 |
|---|---|---|
| `cs_carlos_relic_info` 0x3a0f（空体） | `sc_carlos_relic_info @0x13699d0` | `u16 canBattleTime, u32 buyNeedGold, u32 buyLeft, u8 status, u16 planeLevel, u8 rank, (u16 n + n×string), (u16 n + n×u32), (u16 n + n×u8), u8 punishState, u32 punishTime` = 82B（三行宝箱） |
| `cs_carlos_relic_war_base_info` 0x3a11（空体） | `sc_carlos_relic_war_base_info @0x136c970` | `u8 status, u32 endTime, 岛屿(n×29B), 飞机(n×变长), 榜(n×40B), u32 bigBossEndTimeLong, u16 attack, u16 damage` = 639B（20 岛 + 1 榜行） |

两条都有四个调用方，其中一个是 **`TK_SceneLoading::initDataOnFrame`** —— 客户端每次
加载场景都会自己发，所以不需要找到龙穴按钮，帧也一定会被真机解析。

### 四个「不知道就发错」的点

1. **报名页的三段是并行数组**：先整段名字，再整段价格，再整段 `isOpen`，客户端按
   下标 `objectAtIndex(i)` 贴回同一批 `PM_DragonReward`。三段的 `n` 必须相等。
2. **星级只有一个字节**：`ReadUINT8(&rank)` 在名字列表**之前**读一次，然后对每行
   `setRank(rank)`。所以三行宝箱同色（本服发 5）。
3. **`natureType` 只能 1..20**：`PM_LayerDragonMain::init @0x15895xx` 用
   `this + (nature-1)*8 + 0x348` 索引自己的槽位，又用 `nature + 61000` 找 CCB 占位
   （61001..61020）。`xml/item/dragonmine` 里 24 行中四行是 NPC（`enchant` 1001..1004，
   小智/小霞/武藏/小次郎），发出去会索引到 232+，**越界写**；catalog 只收 1..20。
4. **`targID == 6` 是大 boss 分支**（用服务端 posX/posY 定位），而且岛屿 map 的 key 是
   `(signed char)targID`，所以岛上 id 用 `100 + nature`：唯一、避开 6、塞得进 u8。

飞机列表发 0 行是安全的：`PM_DragonManager` 构造函数自己 new 了「我的飞机」
（manager+0x140），`PM_NodeSmallBossPoint::setData` 里 `getMyPlayer()->getTargetID()`
不会空指针（只有 `cs_carlos_relic_self` 0x3a24 会写它）。

### 服务端模型（schema v31 `dragon`）

`(role_id PK, day, plane_level, battles_used, bought, box_opened, sign, attack, damage,
punish_until)`。当日计数带 `day`，`Role::DragonToday(day)` 跨天清零（和
`dojang_daily`/`arena_daily` 同一路子）；`box_opened` 是位图，`isOpen = bit == 0`。
阶梯全是本服取值（`kDragonBattlesPerDay=3` / `kDragonBuyMax=3` / `kDragonBuyGold=20000` /
`kDragonBoxGold={50000,20000,10000}` / `kDragonIslandMaxHp=100000`），战场窗口是
「今天 0 点 → 次日 0 点」（`LocalDayEnd`），所以永远开着、倒计时一直在动。

### 真机

1. `pkill 12381` + `m5_launch.sh`（schema v30 → v31 迁移）：`[db] schema at version 31
   (was 30)`，进主城时服务端日志自己出现
   `dragon info role=1 battles=3/3 buy_left=3 plane=1 boxes=3 opened=0x00` 与
   `dragon war info role=1 islands=20 roles=1 end=1794585600 attack=0 damage=0`。
2. `tools/frida_dragon_state.py`（新探针）重发两条命令后读 `PM_DragonManager`：
   `boxes=3` / `rows island=20 role=1 craft=0` /
   `canBattleTime=3 planeLevel=1 buyNeedGold=20000 buyLeft=3` /
   `isSign=1 isInWar=1 endTime=1794585600` / `attack=0 damage=0 punish 0`。
   行数是**数构造函数调用次数**（`PM_Dragon_island::create` 等），不猜 `std::map` 布局。
3. 模块宿主：`--press info --expect dragon_info`（82B，三行名字/价格/可否开全对）、
   `--press war --expect dragon_war`（639B，20 岛 101..120 / nature 1..20 / 100000 血，
   1 行榜 `level=50`），`--remove` 自净。
4. 主城**没有**龙穴节点：`frida_ui_text.py` 的 78 行场景树里搜不到「龙穴」/`PM_LayerDragon*`，
   所以渲染侧仍然没验（入口在飞行/世界那套 UI 上）。

### 两个新坑

1. **`frida_module_host.py` 的 `decode` 没有 `u64`**：未知类型返回 0 **且不前进游标**，
   `dragon.json` 第一版读 `maxHp` 得到 0、之后整帧错位（`targID` 变成 100000/0/…）。
   补上 `u64`（两个 u32 拼，JS 在 2^53 内精确）后一字不差。以后读到 `u64` 先查宿主。
2. **`persistence_check.py` 只删 `args.db`**：上次异常退出留下的 `-wal`/`-shm` 会让
   SQLite 拒绝打开刚被删掉又重建的库，症状是 `phase 2: server did not listen on 12387`
   （`server.start()` 抢不到端口，因为进程已经退出）。现在三个后缀一起删。

另一个**不是坑但会浪费时间**的：`kSchemaVersion`（`repository.cpp:74`）是独立常量，
只改 `Migrate()` 的最后一步不改它，重启会打
`schema version 31 is newer than this binary (30)` 然后**直接不开库**。

### 基线

```
build ✓  self-test ✓  ctest ✓
vertical_slice 194 ×2   persistence_check 156   schema v31
```

---

## 2026-11-13 批 4 模块 3 写操作：龙穴闭环（0x3a0d / 0x3a18 / 0x3a1c / 0x3a1f / 0x3a21）

上一轮把龙穴的两帧「查询」做完了，这一轮补写操作，让这个模块从「能看」变成「能玩」。
规格 `M23_DRAGON.md` §2.5 / §3。

### 五条命令的帧

| 命令 | 请求 | 回包（解析方） | 语义 |
|---|---|---|---|
| `cs_carlos_relic_sign` 0x3a0d | `u8` 岛号（`goDragonSign` 传 `selected+1`，1 基 `nature`） | `u8 status`（`sc_carlos_relic_sign @0x1367c08`） | **1 = 报名成功**（文本 50000110 + `setIsSign(1)`）；2 = 20000390；3 = 50000119 |
| `cs_carlos_relic_unrequest` 0x3a21 | 空 | `u8 status`（内联在 `onServerMsgRecv`） | 0/1 都清 `isSign` |
| `cs_carlos_relic_buy` 0x3a1f | 空 | `u8 status` + `u16`（丢弃）+ `u16 buyLeft` + `u32 buyNeedGold`（`@0x1368060`） | **0 = 扣款成功**（客户端 `canBattleTime +1`） |
| `cs_carlos_relic_attack` 0x3a18 | `u32 targID` | `u8 status` + `u16` + structDatas + `u32 targID` + **岛屿 `updatePart`（25B）** + `p_reward` + `u8`（`@0x136bea4`） | 1 赢 / 2 输，其余状态只弹提示 |
| `cs_carlos_relic_open_reward_box` 0x3a1c | `u8` 箱号 | `u8 status` + `u16 n` + `n × p_reward`（`PM_LayerDragonReward::onServerMsgRecv @0x1590408`） | 1 = 有奖励 |

### 三个必须知道的点

1. **岛屿行有两种长度**。战场帧的 `PM_Dragon_island::update` 是 29 字节（以 `u32 targID`
   开头）；攻击帧先自己读 `u32 targID` 去 `getDragonIslandBy`，再调
   `updatePart @0x13692xx`，所以那一段是 **25 字节，没有 targID**。按 29 字节写不会报错，
   只会让后面的 `p_reward` 整体错位 4 字节 —— 第一版实测 `islandState` 直接读成 120
   （= targID），后面 `nowHp` 变成 429496729600000。
2. **岛屿血池是全场共享的**，不是每人一份。所以它单独一张 `dragon_island(targ_id,
   max_hp, now_hp)`（schema v32），打一次岛就 upsert 那一行，**不进 `SaveRole` 事务**
   （`SaveRole` 是「这个角色的一批状态」，血池不是它的一部分）。没有行 = 满血，
   所以新岛不需要初始化作业；打到 0 就停在 `islandState 2`。
3. **`0x3a1d` 和 `0x3a22` 在真机上截不到帧**：前者挂在 `PM_LayerDragonReward` 自己注册的
   response object 上（面板没开就没人接），后者内联在 `PM_DragonManager::onServerMsgRecv`
   里、第二个参数不是 `SerBuffer*`（是 `*(SerBuffer**)(param_2 + 0x18)`），宿主
   `peekBytes(this.context.x1)` 读到 0 字节。宝箱只能靠服务端日志 + `box_opened` 列验；
   0x3a22 则靠客户端自己飘的那条绿字 —— **`您离开了巨龙遗迹的队列！`**，
   顺手告诉我们这个玩法在客户端里叫「巨龙遗迹」。

### 服务端模型

- `sign`：报名位，1 才允许打岛（0x3a18 的 status 3）；重复报名回 2、岛号不在 1..20 回 3。
- `battles_used`：当日挑战次数，`3 - battles_used` 就是面板徽章；**输也扣一次**。
- 买次数（0x3a1f）：扣 `kDragonBuyGold=20000` 金币，`bought+1`，并 **`battles_used-1`**
  ——回补一次当日挑战。面板徽章读的是 `3 - battles_used`，另建一个「买来的次数」池子
  没有任何读者。
- 打岛（0x3a18）：`ResolveBattle` 确定性战斗，玩家 = 队伍第一只精灵，
  敌方 = `kDragonEnemyType`(5020，`dragonmine` 只给矿名没有 general id)，
  **等级 = min(1 + nature, 出战精灵等级)**。不封顶的话 1 级精灵面对 20 级岛永远打不动，
  `报名 → 打 → 开箱` 这条链就断了。只有**赢**才降血池（`now_hp -= 实际伤害`，夹 0），
  `attack+1`、`damage += 实际伤害`（u16 封顶），按 `伤害/10` 发金币。
- 开箱（0x3a1c）：`quality` 来自 `xml/item/dragonBox`（5/4/3），付
  `金币 = quality*1000`、`钻石 = quality*10`、`徽章 = quality*100`；
  徽章走 **item 20006**，因为 `PM_LayerDragonReward` 对这个 id 特判成
  `TK_MessageTitleWithDetail`（「获得 徽章 x N」），这是宝箱唯一的上屏反馈。
- 攻击后补一条 **0x3a13 `sc_carlos_relic_war_update`**（`u16 n + n×飞机`、`u16 attack`、
  `u16 damage`）。本服飞机恒 0 行，这条推送只用来刷战场页底下那两个数字。

### 验收

```
build ✓  self-test ✓  ctest ✓
vertical_slice 206 ×2   persistence_check 162   schema v32
```

- vs 新增 12 条（28h–28o）：报名一次 / 重复 / 坏岛号、攻击帧逐字段 + 整帧读干净、
  金币 = 伤害/10、0x3a13 推送、战场快照跟着动、买两次、开箱奖励 + 拒绝重开、
  报名页反映结果、取消报名后再打被拒、未知 targID 被拒。
- pc 新增 phase 40 六条：种两行 `dragon_island`（99000 / 0）后重启读回（0 那座
  `state == 2`）、打岛后**库里的 `now_hp` 等于回包里的 `now_hp`**（这条才证明是 handler
  写的）、开箱 + 重开被拒、重启后血池/计数/位图全在、取消报名清位。

### 真机（08:0x）

`pkill 12381` → `m5_launch.sh` → `[db] schema at version 32 (was 31)` → `M5 PASS`，
然后模块面板逐个按：

```
sign    dragon_sign 1B 01 status=1
hit20   dragon_attack 250B 01 00 00 … status=1 flag=0 fighters=3 uid=1 type=5020 slot=1
                                  hp=1459 maxHp=1459 attack=389 …（整帧解码到底）
war     dragon_war 639B … targID=120 nature=20 nowHp=98541 … attack=1 damage=1459
buy     dragon_buy 9B 00 00 02 00 02 00 00 4e 20 status=0 battles=2 buyLeft=2 buyNeedGold=20000
box1    （截不到）服务端：[world] dragon box role=1 index=1 quality=4 coin=4000 diamond=40 badge=400 opened=0x03
unreq   （截不到）客户端飘出：您离开了巨龙遗迹的队列！
```

库：

```
dragon        = (20261113, plane 1, battles_used 1, bought 1, box_opened 0x03,
                 sign 1, attack 2, damage 2918)
dragon_island = (120, 100000, 97082)
```

客户端全程活着（截图里主城 + 自建面板 + 「巨龙遗迹」绿字），两次攻击帧（含战斗块）
都没有把它带进新场景 —— 因为这个客户端根本没有龙穴 UI。

### 复位真机状态

```bash
sqlite3 data/pkq.db "delete from dragon_island;
  update dragon set sign=0,battles_used=0,bought=0,box_opened=0,attack=0,damage=0;"
```

---

## 2026-11-13 批 4 模块 2 切片 2：加能量 + 家园日志（0x4eff / 0x4f02）

上一轮把龙穴的「报名 → 打 → 开箱」接成闭环；这一轮回头补家园，让种植从「能种能收」
变成「有加成、有日志」，schema 一行没动（还是 v32）。规格 `M22_HOMELAND_FARM.md` §2.4。

### 两条命令

| 命令 | 请求 | 回包（解析方） |
|---|---|---|
| `cs_homestead_addenergy` 0x4eff | `u32 ownerRoleID, u8 machineNumber` | `u32 roleID` + `u8 number` + `u8 energyTimes` + `u32 addEnergy` + `u32 addEnergyStop`（`sc_homestead_addenergy @0x13f07b4`） |
| `cs_homestead_get_log` 0x4f02 | 空 | `u16 n` + `n × (string roleName, u8 type, u8 mark, string target, u8 machineNumber, u32 triggerTime)`（`sc_homestead_get_log @0x13f0a20` → `PM_HomeSteadLog::read @0x13f99c4`） |

### 两个「字段名骗人」的地方

1. **`addEnergy` 是收获加成百分比，不是加速**。第一眼会当成「缩短生长时间」——
   毕竟它和 `addEnergyStop` 成对出现。实际证据三条：
   `PM_LayerMachineInformation::updateMonster` 把它 `sprintf("%d%%")` 印在机器面板上，
   并折进产量 `base + (种子 + 科技 + addEnergy) * base / 100`；
   `canAddEnergy @0x13f8a54` 要求 **`addEnergyStop < now`**（所以它是冷却结束时间）；
   全库没有任何地方拿 `addEnergy` 去减 `endSecond`。
   本服因此实现成 `add_energy += 10`、`add_energy_stop = now + 30`、每日 3 次，
   收获时 `harvest * (100 + add_energy) / 100`（面板上的 `+N%` 和真正结算同一个数）。
2. **信息块第一个 u8（+0x20）是 `energyTimes`，不是角色等级**。
   `getEnergyTimes`/`setEnergyTimes @0x13f9xxx` 动的就是字节 +0x20，
   `PM_LayerHomeLandMain::updateHomeLandBaseInfo` 把它和 `matingTimes` 并排印在
   金币/声望上方；信息块里**根本没有等级字段**。切片 1 写的是 `min(level,255)`,
   所以真机上「剩余加能量次数」一直显示成 50。这一轮改成 `3 - 当日已用`。

### 服务端模型

- 加能量：`Role::HomelandMachine::add_energy` 累加百分比，`add_energy_stop` 是冷却结束；
  每日次数走 `role_daily`（`kDailyHomeEnergy = 5`），上限 `kHomeEnergyPerDay = 3`。
  生效条件 = 地主是自己 + 有种子 + `end_sec > now` + 冷却已过 + 还有次数；
  否则原样回当前值（客户端按同一组条件灰按钮，所以不会漂移）。
- 日志：`World::homeland_logs_`，每角色一个 `deque`，上限 19 行（客户端也只留 0x13），
  **只在内存**——日志是纯 UI 便利，不值得像 `mail` 那样配表加清理作业；重启清空。
  这一条被写成了断言（phase 41 重启后 `u16 n == 0`），同时断言 `energyTimes` 是落库的。
- 收获：`coin = harvest * (100 + add_energy) / 100`；徽章不变。

### 唯一没做的：地块解锁 0x4ef1（故意的）

它的回包是**一行 24 字节机器行、没有失败通道**（`sc_homestead_unlock_machine` 只在读成功时
`CCArray::addObject`），而本服六块地全开：无论回什么都会让客户端数组里多出第 7 块地，
不回又违反一问一答。真要做，得先把「下发几块地」改成从库里读解锁数，那是另一刀
（会改 `get_info` 的形状 + vs 的六块地断言）。写进 `M22` §4.1。

### 真机（09:2x）

`pkill 12381` → `m5_launch.sh` → `[db] schema at version 32 (was 32)`（没有迁移）→
`M5 PASS`。之后按面板：`[ seed ]` `[ energy ]`×2 `[ log ]`，服务端：

```
[world] homestead info role=1 energy=3/3 machines=6 1:- 2:- 3:- 4:- 5:- 6-
[world] homestead seeding role=1 machine=1 seed=30005 end=1794533184 harvest=10137
[world] homestead addenergy role=1 machine=1 applied=1 bonus=10% cooldown=1794533098 energy=2/3
[world] homestead addenergy role=1 machine=1 applied=1 bonus=20% cooldown=1794533167 energy=1/3
[world] homestead log role=1 rows=2   ->  rows=3
```

库：`homeland_machine = (1, 1, 30005, 1794533064, 1794533184, 10137, 20, 1794533167, 1)`
（第 7 列 `add_energy = 20`，两次各 +10）。

**六条回包一条都截不到**：连 `PM_HomeLandInterface::onServerMsgRecv @0x13f1978`
（0x4exx 的总派发）都 hook 了、按下按钮零触发。也就是说家园这一族回包只在活着的
家园场景里派发，主城下客户端只是「发了请求、收到回包、丢掉」。面板按钮全部改成
fire-and-forget，验证靠服务端日志 + 库。这就是 `M22` §4.2 的结论在切片 2 上的再确认。

### 基线

```
build ✓  self-test ✓  ctest ✓
vertical_slice 213 ×2   persistence_check 166   schema v32（没动表）
```

---

## 2026-11-13 家园场景入口：灰的是建筑等级，不是 VIP（36649cd）

上一轮把「主城家园图标灰」归到 `xml/functions` 的 `type=401 level=25 vip=1`，这一轮
在真机上把这条推翻了。

### 入口不是 401，是 805 种植园建筑

`frida_ui_text.py --nodes` 在主城读到的节点是 `PM_NodeFunctionShow` +
`"等级:0 种植园"`，不是 401 的 `name_lianjingongchang.png`。
`PM_LayerHome::initFunctions @0x16ea664` 建的是
`PM_NodeFunctionShow::create(0x325, 1)`（0x325 = 805），`xml/functions` 里 805
同样是 `level=25 vip=1`。

### vip 属性客户端根本不读

- `PM_FunctionItem::init @0x13b0de4` 只解析 `type`（+0x20）与 `level`（+0x22），
  没有 `vip`；
- 全库唯一读 XML `vip` 属性的是 `PM_ActivatyRestrict::init @0x13b08a4`，只服务于
  `xml/functions` 的 `<restricts>`（聊天/精英/卡洛斯等），401/805 都不在表里；
- `PM_NodeFunctionShow::showLockEffect @0x1b23d64` 的判据是
  `TK_RoleData::getLevel() < PM_FunctionItem::getNeedLevel()`，角色 50 级、功能 25 级，
  早就通过。

所以灰的真正原因是 `homeland_build`：server type 2（种植园）的 level = 0。
客户端给 0 级建筑画锁 +「暂未开启」。用现成的 `cs_home_build` 0x5143
（`--fire 5143:5144:00000002`，5000 金币）升到 1，重进主城后标签变
`等级:1 种植园`、建筑亮起，而角色的 `sc_role_info` 第 13 字段 `setVipLevel`
仍然是 **0**——图标亮起与 VIP 无关。

### 进场景先崩在 0x3d55

点种植园后 `PM_LayerHomeLandMain::onLoadingScene` 发 `cs_homeboss_info` 0x3d55，
generated stub 回的 0x3d56 让 `PM_NodeHomeBossBoss::init` 拿到 null card：

```
#00 PM_HomeBossImage::getCard()+0        pc 0x12eb798  fault addr 0x20
#01 PM_NodeHomeBossBoss::init+276
#02 PM_NodeHomeBossBoss::create+52
#03 PM_LayerHomeLandMain::sc_home_boss_info+360
#04 PM_LayerHomeLandMain::onServerMsgRecv+1128
```

`World::ShouldAnswer` 现在把 0x3d55 静默（和 `cs_activity_get_list` 同类），场景不再
建那颗 boss。这不是家园玩法的一部分，龙穴/家园的帧都不需要它。

### farm.json 的 handler 偏了 1 MiB

宿主是 `base + handler`，所以 JSON 必须是运行时偏移（Ghidra vaddr - 0x100000）。
`tools/modules/farm.json` 原来写的是 Ghidra 地址，六个 hook 全部落在 1 MiB 之外，
`--expect` 一条都不命中。现在：

| 回包 | 入口（Ghidra） | JSON |
| --- | --- | --- |
| 0x4eee | `sc_homestead_get_info @0x13f02fc` | `12f02fc` |
| 0x4ef8 | `PM_LayerHomeLandMain::sc_homestead_seeding @0x16f7838` | `15f7838` |
| 0x4ef6 | `PM_LayerHomeLandMain::sc_homestead_harvest @0x16f789c` | `15f789c` |
| 0x4ef4 | `PM_LayerHomeLandMain::sc_homestead_uproot_seed @0x16f7984` | `15f7984` |
| 0x4f00 | `sc_homestead_addenergy @0x13f07b4` | `12f07b4` |
| 0x4f03 | `sc_homestead_get_log @0x13f0a20` | `12f0a20` |

三个动作不再共用 `updateMachineWithSerBuffer @0x16f7314`：那个入口会在同一位置重复
peek，三条日志变成同一行；改成各自的 `sc_homestead_*` 入口后，seeding / harvest /
uproot 的 24 字节行不再混。

### 真机结果

`--module farm --press info,seed,energy,log,harvest,uproot --expect ...` → **PASS**，
六条名字全部命中；服务端同一次会话的 `out` 是 185 / 24 / 14 / 2 / 24 / 24 字节。
收获那次是未熟拒绝（`left=114`），拔苗后 `uproot` 回全 0 行，正好对上 §2.2 的
「一条机器行」布局。客户端 pid 不变，`logcat` 无 `signal 11`。

### 基线

```
build ✓  self-test ✓  ctest ✓
vertical_slice 212 ×2（HEAD 实测；旧记 213 是计数偏差）  persistence_check 166  schema v32（没动表）
```

## 2026-11-13 龙穴切片 3：激活 / 详情 / 共享岛广播（`bc2ae76`）

### 三条命令的布局

`PM_DragonManager::onServerMsgRecv @0x136ce44` 注册的 request+1 还剩三条：

- **0x3a1a → 0x3a1b** `cs_carlos_relic_active(int targID)`。请求体是 `u32`；
  `sc_carlos_relic_active @0x136c020` 先读 `u8 status`，只有 1 才继续读 `u32 targID`
  + `PM_Dragon_island::updatePart`（25 字节，和攻击回包里的岛段完全一样）。
  status 2..6 只弹各自的文案、不读尾巴。客户端调用点是
  `PM_NodeSmallBossPoint::onActivateClick @0x1c194c4`、`PM_LayerDragonFight::onActiveClick`、
  `PM_NodeDragonAirCraft::toDetail`：飞机开到岛旁边、目标 id 对上后才发。
- **0x3a25 → 0x3a26** `cs_carlos_relic_role_dtl(int, int)`：请求体两个 `u32`；
  `sc_carlos_relic_role_dlt @0x1368ca0` 是 `return 1` 的空 stub，**不读任何字段**。
- **0x3a29 → 0x3a2a** `cs_carlos_relic_island_detail(int)`：请求体一个 `u32`；
  `sc_carlos_relic_island_detail @0x1369020` 同样是空 stub。
- **0x3a2f** `sc_carlos_relic_update @0x136c1c8`：`u16 n` 飞机行 + `u16 n` 岛行
  （每行 `u32 targID` + `updatePart`）+ `u32 bigBossEndTime`（写 manager+0x184）+
  `u16 attack` + `u16 damage`。原来只发 0x3a13（自己的计数器），没有这条广播；
  攻击后其他会话看不到共享血池的变化。

服务端：0x3a1a 只回显当前岛行（本服没有飞机实体，不产生移动/开战状态；未知 id 回
`status 2`），0x3a25/0x3a29 回空帧；攻击成功后 `BroadcastDragonIslandUpdate` 遍历所有
登录会话，按每个角色自己的 `DragonToday(today)` 填 attack/damage，再 `QueuePush(0x3a2f)`。
没有改 schema。

### 断言与真机

`tools/vertical_slice.py` 新增 28j'（0x3a2f 的岛行/计数器）、28j''（0x3a1a 的正常 +
未知 id）、28j'''（两条空帧），同一个 `/tmp/vs.db` 跑 vs1/vs2/vs3 都是
**214 PASS**；`persistence_check` 仍是 **166**（新命令无状态，没有新 phase）。
真机（新二进制 12381、冷启动到主城、客户端 pid 6536）用自建面板：

```
--press roledtl,detail20,active20 --expect dragon_role_dtl,dragon_island_detail,dragon_active
  dragon_role_dtl 0B / dragon_island_detail 0B
  dragon_active 30B status=1 targID=120 state=1 nature=20 maxHp=100000 nowHp=97082
  -> PASS
--press hit20 --expect dragon_attack,dragon_war_update,dragon_update
  dragon_update 41B … nowHp=94164 attack=4 damage=5836
  dragon_war_update 6B crafts=0 attack=4 damage=5836
  dragon_attack 250B … islandNowHp=94164
  -> PASS
```

五条回包都进了真实的 `PM_DragonManager`，`decode` 后 `pos == len`；服务端日志里
`push cmd=0x3a13 out=6B`、`push cmd=0x3a2f out=41B` 各一条。

### 面板入口：这轮确认是客户端入口债

- `PM_LayerHome::onDragonClick @0x16e688c` 只发 0x3a0f/0x3a11 两条查询，**不建面板**。
- 面板创建点在 `PM_LayerUnionPlaneSign::onServerMsgRecv @0x1983094`（公会飞机页）和
  `PM_LayerDragonOpen::onServerMsgRecv @0x158cd18`（开场动画层）。
- 主城公会入口 `等级:0 公会` + `TK_NodeUinionEntry`「暂未开启」；本服没有公会模块。
- 直接 `PM_LayerDragonMain::create @0x158a130`：先崩在
  `PM_NodeSmallBossPoint::create(1)`（大 boss 的 `obj_dragon_bigboss` /
  `obj_dragon_bossopen` 成员在独立创建时为空），把 `param_1` 强改成 0 后过了 boss，
  仍崩在 `init` 的后续成员上。**面板依赖开场层/公会页准备的状态，不能脱离入口单独
  create。** 这条不再占服务端帧的账；要看渲染得先补公会/飞机入口。

### 基线

```
build ✓  self-test ✓  ctest ✓
vertical_slice 214 ×2（vs1/vs2；另跑 vs3 也全绿）  persistence_check 166  schema v32（没动表）
```

### 0x3a2f 的残余

只验了攻击者自己那份广播（攻击者也在 `sessions_` 里）；没有开两个并发客户端抓第二个
socket。遍历代码是直的，但这条不宣称「多客户端已验」。

---

## 2026-11-13 —— 龙穴大 boss 行（`e87cd43`）

### 这轮补的是什么

切片 3 收尾时留了一条「大 boss 只到帧/倒计时层」的小尾巴：nature 6 原来发
`targID 106`，而客户端的大 boss 分支按 **`natureType == 6`** 建点、按
**`targID == 6`** 跳过「已经激活」检查；`bigBossEndTime` 的短字段（+0x184）只有
0x3a2f 会写，0x3a12 只写 +0x188 的 Long。结果就是面板里大 boss 点用的是普通岛
逻辑，`ticktime` 读到的 +0x184 又是 0，倒计时不显示。

### 客户端契约（已复核）

- `PM_LayerDragonMain::init @0x15895xx`：`*(char*)(node+0x20) == 6` 走
  `PM_NodeSmallBossPoint::create(1)`，读服务端 `posX/posY` 和岛状态（+0x1c）。
- `PM_NodeSmallBossPoint::onActivateClick @0x1c194c4`：`targID == 6` 时跳过
  「已经激活」检查，直接发 0x3a1a；所以 6 必须是 targID，不能是 106。
- `PM_LayerDragonMain/tikctime.c`、`PM_NodeSmallBossPoint/ticktime.c`、
  `onResetWnd.c`：拿 vtable +0x70 和 `PM_DragonManager::getBigBossEndTime` 比，
  读的是 **short +0x184**；这个字段只由 0x3a2f 写。
- 0x3a2f 布局：`u16` 飞机行 + `u16` 岛行（`u32 targID` + 25B updatePart）+
  `u32 bigBossEndTime` + `u16 attack` + `u16 damage`。

### 服务端

- 新增 `DragonTargIdForNature(nature)`（6 → 6，其余 100 + nature）和
  `DragonNatureForTargId(targ_id)`；0x3a12 的岛表、0x3a1b 回显、0x3a19 回包都改走
  这两个函数。
- `DragonIslandAt` 先按规范 id 校验 catalog，再查内存/数据库；旧库里残留的
  targID 106 行会被拒绝，不会假装成 106 号岛。
- 0x3a11 回包写完后，给 `DragonIslandAt(6)` 补一条 `PushDragonUpdate(..., 6, ...)`，
  `bigBossEndTime = end_time`；这样刚打开面板就带倒计时，不用等第一次攻击。
- 抽出 `PushDragonUpdate(session, role, targ_id, island, big_boss_end)`；攻击广播
  `BroadcastDragonIslandUpdate(..., big_boss_end)` 现在传 `LocalDayEnd(now)`，
  不再写 0。大 boss 仍和普通岛共用 100000 血池和攻击公式，没有独立
  `PM_NodeBigBossPoint` 实体或阶段切换。

### 断言与真机

`vertical_slice` 新增 28g''（0x3a11 后的 0x3a2f：targID 6、nature 6、满血、
`bigBossEnd == endTime`、计数器 0），28j' 的 `bigBossEnd` 从 0 改成 `endTime`；
28g 的 targID 断言改成 nature 6 → 6。同一个 `/tmp/vs.db` 跑 vs1/vs2/vs3 都是
**215 PASS**；`persistence_check` 仍是 **166**（只改了 nature 6 的映射断言）。

真机（新二进制 12381、冷启动到主城、客户端 pid 7199）：

```
--press war --expect dragon_war,dragon_update
  dragon_war 639B … nature 6 行 targID=6；其余 101..105、107..120
  dragon_update 41B … targID=6 nature=6 maxHp=100000 nowHp=100000
                    bigBossEnd=1794585600 attack=4 damage=5836
  -> PASS
--press buy,hit20 --expect dragon_buy,dragon_attack,dragon_war_update,dragon_update
  dragon_buy status=0 battles=1 buyLeft=1 buyNeedGold=20000
  dragon_update 41B … targID=120 nowHp=92705 bigBossEnd=1794585600 attack=5 damage=7295
  dragon_war_update 6B crafts=0 attack=5 damage=7295
  dragon_attack 250B … islandNowHp=92705
  -> PASS
--press buy（补到 battles=1）后 --fire 3a18:3a19:00000006
  dragon_attack 250B … targID=6 nature=6 islandNowHp=98541
  dragon_update 41B … targID=6 nature=6 nowHp=98541 bigBossEnd=1794585600 attack=6 damage=8754
  dragon_war_update 6B crafts=0 attack=6 damage=8754
  -> PASS（大 boss 行能打，客户端 parser 接受 nature 6）
```

`bigBossEndTime` 第一次以非 0 值进入 `PM_DragonManager`（+0x184），`ticktime`
的倒计时字段被真正喂到。面板入口仍按上一节：需要公会飞机页/开场层，不能脱离入口
单独 `create`；第二个 0x3a2f 监听者（另一个并发客户端）也仍未单独验。

### 基线

```
build ✓  self-test ✓  ctest ✓
vertical_slice 215 ×2（vs1/vs2；另跑 vs3 也全绿）  persistence_check 166  schema v32（没动表）
```

---

## 2026-11-13 —— 公会/飞机入口切片（`ca77568`）

### 结论

这一刀不是新玩法，而是把客户端**加载时/开页时就会要**、之前只有 generated 短 stub 的
三条帧补成客户端 parser 真正能读的形状：

1. **公会探测** `cs_family_get_info` 0x3405 → 0x3406。`PM_FamilyInfo::update`
   无论有没有公会都读整行（familyID/name/level/owner/member/…），而 old stub 只有
   `u8 + u32 + u32` 9B，后面字段全部错位。现在回 `noUnion=1` + 全 0/空串 +
   u32 request id，共 **75B**；首字节 1 会让客户端走
   `setIsHasUnion(0)` → `cs_family_create_consume` 0x3409 + `cs_family_get_list` 0x33f9。
2. **飞机阶梯** `cs_carlos_info` 0x39d7 → 0x39d8。`PM_KarosManager::sc_carlos_info`
   读 `u16 canBattleTime, u16 curBuyTimes, u16 buyLeft, u16 planeLevel,
   u16 n + n×u32 mines, u32 winNeedRes, u8 punishState, u32 punishTime`；
   本服回 `3/0/3/1/0/0/0/0`，共 **19B**；这是占位阶梯，飞机报名/攻击尚未实现。
3. **龙穴面板入口** `cs_carlos_relic_self` 0x3a23 → 0x3a24。按
   `PM_Carlos_Player::update` 写全 roleID/serverID、四个坐标、四个 u8、
   name、u128 power、level/speed/skillN，再补两个协议尾部 u32，共 **68B**。
   同时在 0x3a24 前用 `QueuePrePush` 预推一条 **5 岛 0x3a12**，把
   `PM_DragonManager+0xf0` 重建到 `PM_LayerDragonMain::init` 能索引的 1..5。

### 服务端改动

- `include/pkq/world.hpp`：新增 `kCmdFamilyInfo/kScFamilyInfo`、
  `kCmdKarosInfo/kScKarosInfo`、`kCmdDragonSelf/kScDragonSelf` 和飞机常量；
  `World` 新增 `OnFamilyInfo` / `OnKarosInfo` / `OnDragonSelf`、`QueuePrePush`、
  `TakePrePushes`、`pre_pushes_`。
- `src/world.cpp`：三个 handler；`OnDragonSelf` 先 `QueuePrePush(0x3a12)` 再写
  0x3a24；`OnDragonSelf` 的 0x3a12 只发 nature 1..5（0x3a11 仍发 20 岛）。
- `src/main.cpp`：IO 线程在写 reply 之前 `flush_pre_pushes`；有 pre-push 时等
  120ms 再写 reply，避免客户端共享同一 socket fd 的 recv 线程把两帧倒序解析。
- `tools/vertical_slice.py`：新增 28p（family 75B 整帧读干净）、28q（karos 19B
  整帧读干净）。当前 **218 条 ×2**；`persistence_check` **166**。

### 真机

- 冷启动日志：`family info: no union` / `0x3405 out=75B`；
  `karos info: battles=3 buy=3 plane=1` / `0x39d7 out=19B`。
- 主城公会按钮从「等级:0 公会」变成「公会」；加载完成后客户端自己发
  0x3409 `out=8B` + 0x33f9 `out=4B`，说明 `noUnion==1` 分支被走到（不是点击触发的）。
- 公会飞机页 `PM_LayerUnionPlaneSign` 能渲染：`PM_LayerDragonSign`（龙穴报名页）
  + 4 个 `PM_NodePlaneEquipSlot` + 22 个 `PM_NodeAirPlaneIcon`。
- **龙穴主面板仍崩**：`PM_LayerDragonMain::init()+780` ← `create()+36` ←
  `PM_LayerUnionPlaneSign::onServerMsgRecv+616`。5 岛 pre-push 已发出，但
  `this + (nature-1)*8 + 0x348` 的 CCB 槽位仍是 null；说明机场页直接 create
  这条路径没有给 `gui_main_dragon.ccbi` 的成员赋值，不是岛数量问题。
  服务端帧已经就绪，渲染仍是客户端入口债（`M24` §4）。

### 基线

```
build ✓  self-test ✓  ctest 1/1 ✓
vertical_slice 218 ×2（同一 /tmp/vs2.db，vs1/vs2）  ALL CHECKS PASSED
persistence_check 166  ALL CHECKS PASSED
schema v32（没有动表）
```

## 2026-11-13 —— 公会落库 + 飞机状态机（批 4 模块 4，schema v34）

上一节（`ca77568`）只把两帧补成真值：公会探测回「没有公会」、飞机回「三次挑战」。
这一刀把两边都做成真状态，`M24_GUILD_PLANE.md` §8 是规格。

### 要照抄的读包顺序（反编译坐标）

- `PM_FamilyInfo::update @0x1f9575c`：**整行 18 个字段，没有前导 noUnion**——
  `u32 familyID, string name, u16 level, u32 createRoleID, string createRoleName,
  u32 ownerRoleID, string ownerRoleName, u16 curNum, u32 activePoints, string notice,
  u16 n + n×PM_FamilyMember, u32 rank, u32 createTime, u32 familyScore, u32 worldRank,
  string slogan, u128 fightPower, u32 crossRank, string crossName`。
  noUnion 只在 `sc_family_get_info` 的帧头，**而且是反的**（1 = 没有公会）。
- `PM_FamilyMember::create @0x1f8e424` 16 字段、`PM_FamilySummary::create` 16 字段，
  逐字抄进 `tools/vertical_slice.py:read_family_*`。
- `sc_family_create`(0x33fc) 的 `status`：**只有 0 才** `setIsHasUnion(1)`；
  `sc_family_request_join`(0x33fe) 的 `flag` 0/1 决定客户端把那行标「已申请」还是去拉
  「我的申请」页；`sc_family_leacve`(0x340c) 0 才读家族行。
- `PM_KarosManager::sc_carlos_info @0x140ecf8` 的顺序是
  `u16 canBattleTime, u16 curBuyTimes, u16 buyLeft, u16 planeLevel, u16 n+n×u32 mines,
  u32 winNeedRes, u8 punishState, u32 punishTime`（切片 1 已经对上，这一刀只换数据源）。
- `PM_NodeKarosAirCraft::onFightClick` 发 `cs_carlos_attack` = `u32 roleID, u32 serverID,
  u8 targetID`；`sc_carlos_attack` 只有 `status == 1 && status == 2` 才往下读
  `u16 + structDatas`，其余只弹文字。

### 代码

- `domain.hpp`：`Guild` / `GuildMember`（世界级，不属于 role）、`Role::guild_id`、
  `Role::KarosState`（day / battles_used / bought / sign / attack / damage / mine /
  mine_until）+ `Role::KarosToday()`（跨天翻计数器，报名与占矿保留）。
- `repository.cpp`：schema **32 → 34**。v33 建 `guild` + `guild_member`
  （`idx_guild_member_guild`），v34 建 `karos(role_id PRIMARY KEY, …)`；新增
  `LoadGuilds/SaveGuild/SaveGuildMember/DeleteGuildMember/DeleteGuild/LoadGuildId`
  与 `LoadKaros/SaveKaros`，接进 `LoadRoleByAccount` / `SaveRole` 的现有事务。
- `world.hpp`：命令常量与全部状态码（`kFamilyCreateOk=0`…、`kGuildCreateCoin=100000`、
  `kKarosSignOk=0/Already=5/NoBattle=6`、`kKarosAttackWin=1/Lose=2/NotSigned=3/…`），
  以及 `guilds_` / `guild_of_role_` / `guilds_loaded_` / `karos_fights_`。
- `world.cpp`：`LoadGuildsIfNeeded` + `GuildById/Of/ByName` + `JoinGuild` +
  `WriteFamilyInfo` + `WriteGuildMemberRow` + `WriteGuildSummaryRow`，七个 handler
  `OnFamilyCreateConsume/GetList/Create/RequestJoin/Leave/MemberList`；飞机
  `KarosBattlesLeft` + `OnKarosSign/Attack/Unrequest`。`Dispatch` 里新增 9 个 case。
- `catalog.cpp`：`xml/mineisland/mineresource` 解析成 `karos_mines()`（30 条），
  矿 id ≤ 127、`resourcesize` 1..3 决定防守 NPC 等级。
- 顺手修：`fightPower` 的 u128 高 64 位原来写的是 `power >> 32`（应为 0），两处。

### 单机语义（写进规格，避免下一个人以为漏了）

- `cs_family_request_join` 直接批准：没有第二个会长可以点「同意」。
- 房主 `cs_family_leacve` = 解散（`DeleteGuild` 连成员删），因为没人可以继承。
- 飞机矿位只存角色自己的 `karos.mine`（`mine_until = now + 60`），没有全服矿表：
  矿的占有者在原设计里是「另一个玩家的飞机」，单机服不存在第二个人。

### 断言

- `tools/vertical_slice.py` 新增 28r–28w（创建报价/创建整行 `150/150`、创建后再探、
  成员表、第二账号列表+加入、成员退会、会长解散、报名两次、打矿战斗块、矿列表、
  取消报名后 `status 3`）：**218 → 232 条 ×2**，同一个全新 db 上 vs1/vs2 各一遍全绿。
- `tools/persistence_check.py` 追加阶段 42（会长创建 → 两表落库 → SIGKILL 后探测走
  `noUnion==0` 分支 → 解散后两表清空）与阶段 43（报名 → 打矿 1 次 → SIGKILL 后次数
  仍是 2、矿位相同 → 重复报名回 5 → 取消报名回 1 → 未报名打矿回 3 → 可再报名）：
  **166 → 172 条**。

### 基线

```
build ✓（仅 3 条既有 unused-variable 警告）  self-test ✓  ctest 1/1 ✓
vertical_slice 232 ×2（全新 /tmp/vs.db，vs1/vs2）  ALL CHECKS PASSED
persistence_check 172  ALL CHECKS PASSED
schema v34（guild / guild_member / karos 三张新表）
```

### 坑

- 跑 `vertical_slice` 前先确认没有残留 `pkq-server` 占着同一个 db：症状是
  `database is locked` 或 `disk image is malformed`（本轮真有 6 个残留进程）。
- `persistence_check` 里 `read_family_row(r)` 消费的是**同一个 Reader**，行后面还有
  `u32 requestID`，别再对返回的 dict 调 `r.u32()`（本轮写错过一次）。
- 公会名走 `SerBuffer::Write` 的 u16 长度前缀；客户端 `ReadString` 也是这么读的，
  别按裸字节拼。

## 2026-11-13 —— 飞机战场真机渲染 + 0x39d8 买价语义修正（批 4 模块 4 切片 3）

上一刀把公会的世界表和飞机的报名/打矿做成真状态，但战场地图本身没进过。这一刀把
`PM_LayerKarosMain`（真正的飞机战场）在真机上打开了，截图
`artifacts/karos_war_20261113.png`。规格 `M24_GUILD_PLANE.md` §9。

### 开图链路（全部是客户端自己的分支）

```
TK_SceneLoading::initDataOnFrame 每日加载也会发 0x39df
cs_carlos_war_base_info 0x39df -> 0x39e0  status 1
  -> PM_KarosManager::sc_carlos_war_base_info @0x14134e0 置 isInWar(+0x20a)
  -> 0.5s 后 toShowTip -> PM_LayerKarosOpen::create
  -> 那一层发 cs_carlos_self 0x39e4
  -> 0x39e5 -> PM_LayerKarosOpen::onServerMsgRecv @0x175xxx -> PM_LayerKarosMain::create
```

所以 status 必须和 `karos.sign` 绑定：无脑回 1 会让每次切场景都弹一层「进战场」。
另一条路径是已经在飞机页时发 0x39e4——`PM_LayerUnionPlaneSign::onServerMsgRecv`
自己会 create 战场，真机就是这么进的（「进入战场」按钮点不动）。

### 三条反编译结论（都踩过）

1. `PM_KarosManager::getMineTempleteBy(u8)` 查 `xml/item/megamine.xml`，那张表**只有
   5 行**（Id 1..5）。查不到返回 0，`PM_NodeResoucePoint::setData` 不判空就
   `getIslandResource(0)` → 空指针。**矿 id 只能 1..5**。上一刀拿
   `xml/mineisland/mineresource`（63 行）当飞机矿表是错的：那是
   `PM_MineIslandManager`（矿岛玩法）的表。
2. `PM_Carlos_Mine::update` 的 posX/posY 是**无符号除 10**（`umull` + `lsr #35` +
   `strh`），`PM_LayerKarosMain::init` 再 `(float)(int)(short)` 摆节点。负坐标过不去，
   所以坐标系由服务端定（`kKarosMineSpots`，(120,380)…(360,160)，地图单位 ×10）。
3. `PM_KarosManager::sc_carlos_info @0x140ecf8` 的 `u16 n + n × u32` 不是「我占的矿」，
   是**买价表**：它填 `PM_KarosManager+0x100`，`getNeedGold(idx)` 就取
   `*(u32*)(+0x100 + idx*4)`，`PM_LayerKarosSign::onAddClick` 拿它跟钻石比价。
   上一刀把矿 id 当价格发，真机买次数面板显示的是「2 钻」。

其它字段：`winNeedRes` 是战场 HUD「资源：x/y」的分母（发 0 就恒显示 `0/0`，改 3000
后真机是 `0/3000`）；`PM_Carlos_Player` 的 `type` 1 = 攻方（`refresNum` 用它决定显示
`attackerNum` 还是 `defenderNum`，`PM_LayerKarosMain::init` 在 type == 2 时镜像贴图）。

### 代码

- `include/pkq/world.hpp`：`0x39df/0x39e0`、`0x39e4/0x39e5`、`0x39d5/0x39d6`、
  `0x39ea/0x39eb` 四对命令 + `kKarosBuyStatusOk/NoDiamond/Full`、
  `kKarosBuyPrices{100,200,300}`、`KarosMineSpot`/`kKarosMineSpots`、
  `kKarosWinNeedRes`、A/D 出发点、`kKarosPlaneSpeed/Blood`、`kKarosPlayerTypeAttacker`。
- `src/world.cpp`：`WriteCarlosPlayerRow`/`WriteCarlosMineRow` 两个行写入器（0x39e0 和
  0x39e5 共用），`OnKarosWarBaseInfo`/`OnKarosSelf`/`OnKarosBuy`/`OnKarosOwnMine`；
  `KarosBattlesLeft` 把 `bought` 算进每日上限；`OnKarosInfo` 发买价阶梯 + `winNeedRes`。
- `tools/frida_goto_plane.py`：`PM_FunctionManager::goFunction(0x2c4)` 开飞机页
  （`PM_FlyInterface::getFunctionType` 的反汇编立即数就是 0x2c4）。
- `tools/frida_karos_send.py`：在客户端里发任意 karos 帧（复用
  `SocketRequest` + `SerBuffer::WriteBegin/WriteUINT8/WriteUINT16/WriteEnd` 管线，
  地址与 `frida_dev_panel.py` 一致）。

### 真机读数

```
[world] karos sign role=1 status=5 battles=3
[world] karos war role=1 inWar=1 end=1794562424 mines=5 mine=0
[world] karos self role=1 name=vsh11106 level=50
```

`frida_ui_text --nodes`：`PM_LayerKarosMain` + 5×`PM_NodeResoucePoint` +
`00:27:48 后结束` + `我方资源点：0 资源：0/3000` + `敌方资源点：0 资源：0/3000`。
截图里五座岛的守卫精灵就是 megamine 的 1..5（轰天龟甲兽 / 菲尼克斯 / 幽晶黑炎龙 /
阿努比斯 / 海坊主）。

### 断言与基线

- `vertical_slice` **232 → 236 ×2**：28w（0x39e0 整帧 159B）、28x（0x39e5 整帧 57B）、
  28y（0x39d6 买次数）、28z（0x39eb 空包）；28v' 改用 0x39e0 的 `owner` 判归属。
- `persistence_check` **172 → 173**：阶段 43 扩成「报名 + 战场整帧 + 打矿」、
  「买次数 + 占矿 ack」、「重启后 counters 含 curBuy」。
- `build ✓ self-test ✓ ctest 1/1 ✓`，schema 仍 **v34**（没有动表）。

### 坑

- 上一刀把 `Role::KarosToday()` 的返回值当拷贝用（它的返回类型是引用，但写成
  `state = role->KarosToday(...)` 就退化成拷贝），于是买次数只改了内存副本：
  应答里 `curBuyTimes == 1` 而下次 0x39d8 又回到 0。现在用引用。
- `frida` 里 `NativeFunction` 调 `goFunction` 必须落在 cocos 线程：挂在
  `cocos2d::CCDirector::drawScene` 的 `onEnter` 里调一次即可；挂在
  `PM_FunctionManager::onSecond` 上根本不会触发。

---

# 切片 4：让飞机战场动起来（2026-11-13 夜）

## 目标

切片 3 的战场是静态图（5 座矿 + 倒计时 + `资源 0/3000`）。这一刀要让「点矿 → 飞过去 →
占矿 → 资源条涨」整条链在真实帧上成立。

## 反编译结论（三条，全部踩验证过）

1. **`fly` 字节 = 飞机模板 id**。`PM_Carlos_Player::updatePart` 把它写进 +0x90，
   +0x90 就是 `getFly()`；`PM_NodeKarosAirCraft::setData` 拿它去
   `PM_KarosManager::getAirCraftTempleteByID()` 查 `xml/item/megaaircraft.xml`
   （Id 1 滑翔机 60、2 直升机 78、3 巡洋舰 96、4 幽灵飞机 120、5 航空母舰 156）。
   切片 3 当 0/1 布尔发 → 模板为 0 → `setTemplete` 解空。真机堆栈：

   ```
   F libc  : Fatal signal 11 (SEGV_MAPERR), fault addr 0x28
   F DEBUG :  #00 PM_NodeKarosAirCraft::setTemplete+568
   F DEBUG :  #01 PM_NodeKarosAirCraft::setData+312
   F DEBUG :  #02 PM_LayerKarosMain::init+1140
   F DEBUG :  #03 PM_LayerKarosMain::create+36
   ```

   「在飞」不在这一帧里：客户端只比 `start != end` 与 `startSec`
   （`PM_NodeKarosAirCraft::ticktime`）。现在恒发 1。

2. **0x39e0 的 players 表要含自己**。`PM_LayerKarosMain::init` 先遍历
   `PM_KarosManager+0xa0` 为每行建 `PM_NodeKarosAirCraft`，再用 `getMyPlayer()` 的
   `roleID + serverID*1e10` 去 `getCraftByID` 标「我方」。空表 → 矿在、飞机不在，
   0x39ec 的 `upDatePlane()` 找不到节点静默返回。

3. **到达信号是 0x39e2，不是 0x39ea**。`ticktime` 在动画结束（`duration <= elapsed`）
   时把矿的 `lastLook` 置 1 并调 `PM_KarosManager::cs_carlos_mine_detail`；
   `cs_carlos_ownMine 0x39ea` 只是 `PM_LayerKarosRab` 的 3 s 轮询。两条都进
   `World::KarosArriveIfDue()`，谁先到都能落地。

## 帧

```
cs_carlos_mov 0x39e6         u8 矿 id      -> 0x39e7 u8（3 = 不可前往）
cs_carlos_mov_stop 0x39f1    空            -> 0x39f2 空
cs_carlos_mine_detail 0x39e2 u8 矿 id      -> 0x39e3 u8 targID + 矿 updatePart(26B) + u8 占位
                                              + u16 0 (攻) + u16 0 (守)
push 0x39e5 sc_carlos_self                  我方飞机整行 + u16 0 技能
push 0x39ec sc_carlos_update                u16 1 + {roleID, serverID, 玩家 updatePart},
                                            u16 n + n x {targID, 矿 updatePart}
```

`PM_Carlos_Mine::updatePart` = `u8 owner, u8 attackerNum, u8 defenderNum,
u32 gas, u32 nowGas, u32 aGas, u32 dGas, u32 ownSec, u16 posX/10, u16 posY/10`（27B，
加上 targID 就是 0x39e0 里的 28B 行）。

## 服务端

`KarosPlaneState`（会话态，不进 db）：`x/y`、`target`（正飞向的矿）、`at_mine`、
`arrive_at`、`arrived_at`。`karos` 表仍然只存 `sign / battles_used / mine / mine_until`，
所以重启后飞机回 A 点、矿的归属还在（pc 阶段 43 断言了这两条相反的语义）。

- 移动：`arrive_at = now + max(2, ceil(距离 / 60))`；`aGas` 在落地后按 50/s 累加，
  60 s 采满一矿（= `kKarosWinNeedRes`）。
- 落地：贴坐标、`at_mine` 置位、`mine = 矿`、`mine_until = now + 60` 并 `SaveRole`。
- 停在原地：`0x39f1` 清 target/at_mine。

## 断言

- `vertical_slice` **236 → 240 ×2**：28z（0x39e6 两帧推送内容）、28z'（0x39e2 整帧 33B
  + 落地后的 0x39ec 只剩矿行）、28z''（0x39ea 续期 + `aGas ≥ 50 × 2` + `0x39f1`）。
  顺带把 `fly == 0` 的旧断言改成 `fly == KAROS_AIRCRAFT_ID`。
- `persistence_check` **173 → 174**：阶段 43 加「飞过去 + 落地占矿」，重启断言补
  「`karos.mine` 落库 / 飞机从 A 点重生」。

## 真机

`PM_LayerKarosMain` 重开成功：`00:28:37 后结束`、`资源 0/3000`、5 座岛。发 0x39e6 到矿 3、
等 6 s 再发 0x39ea，第三座岛（阿努比斯）出现**青色采集环**（`aGas/gas`）和归属角标 `×01`：

```
[world] karos move role=1 mine=3 status=0 travel=6
[world] karos own mine role=1 mine=3 arrived=1 at=(400,360) gas=0
```

**欠账**：修好 `fly` / players 表之后模拟器上的客户端启动连挂两次
（红包广告挡在 loading 场景之前 + ANR），「我方飞机精灵出现在图上」没能在本轮复现，
只有反编译 + 协议断言支撑。下次上真机先补这一张。

## 新工具

- `tools/frida_karos_war.py`：`PM_KarosManager::toShowTip()` 只在 `+0x13c == 0` 时弹提示层，
  而那个标志在容器（tag 0x65）没打开时也会被置上，于是第二次探测再也进不去战场。
  这个工具清掉标志再调 `toShowTip`（`getInstance` 0x1312234 / `toShowTip` 0x1308718，
  allsyms 值即文件偏移，**不要再减 0x100000**）。

---

# 切片 5：资源条真的会涨 + 客户端不吭声也能落地（2026-11-14）

## 目标

切片 4 留下的两句欠账：真机「我方飞机精灵出现在图上并飞过去」没复现，以及更硬的
「占矿之后顶上 `资源：x/3000` 一直是 0」。

## 结论一：资源条不动的真因是「客户端根本不问」

`PM_LayerKarosMain::tikctime` 每帧把 `PM_Carlos_Mine::getAGas()` 求和写进 HUD 那条
`资源：x/y`，矿对象就在 `PM_KarosManager+0xd0` 的 `std::map<s8, PM_Carlos_Mine*>`
（`getMineBy @0x14094c8` 的查找根）里，而能让它变的只有帧：

- `cs_carlos_ownMine` 0x39ea 是 `PM_LayerKarosRab::onRabClick` 的**点击**，
  切片 4 写的「3 s 一次刷新轮询」是错的（反编译 `PM_LayerKarosMain::tikctime`
  里没有任何 send）；
- 心跳 0x271d 是 10 s 一次，`QueuePush` 又只在下一个请求回来时才冲刷。

所以服务端必须自己按秒推 0x39ec。这是本仓库第一个**异步**推送，实现要点：

- `World::AttachTimedPush(session, writer)`：IO 线程在 `ServeFramedConnection` 里装一个
  `write_timed` 闭包（同一把 per-socket `write_lock`，因为客户端同一个 fd 上有多个 recv
  线程，半帧会被撕开）；
- `World::PushKarosCollectionTick()`：`TickLoop` 里按 **wall clock** 每秒一次。
  **不能**用 tick 取模——这台机器上模拟器满载时循环跑不到 20 TPS，实测一整轮只在
  tick 600 触发过一次；
- `WriteTimed()` 用 `MSG_DONTWAIT`：对端不读就丢这一帧（下一秒还有新的），
  绝不让世界 tick 卡在一个死客户端上；只写了一半时仍走阻塞路径补完，避免流错位；
- 帧在 `mutex_` 里组、锁外写。

## 结论二：0x39ec 必须发整张盘

`PM_KarosManager::sc_carlos_update @0x14126b0` 开头就是

```
CCArray::removeAllObjects(this + 0x128);   // players
CCArray::removeAllObjects(this + 0x130);   // mines
```

再按帧里的行重新 `addObject`。切片 4 只发「自己踩着的那座矿」，等于每次更新都把另外四座
从 manager 的数组里摘掉。现在统一走 `World::KarosUpdateBody()`：**我 + 五座矿**
（只有真正踩着的那座记 `aGas`），所有 0x39ec（回包后的即时推送、按秒推送）都过它。

## 结论三：到点必须自己落地

`KarosArriveIfDue()` 原来只被 `cs_carlos_mine_detail` 0x39e2 和 0x39ea 调用，而 0x39e2 是
客户端飞行动画结束时 `PM_NodeKarosAirCraft::ticktime` 发的。战场 `endTime`（30 分钟）
一过，客户端 tick 就停 → 服务端永远等不到落地，`at_mine` 卡 0。真机就是这么卡住的
（飞机画面上停在矿上，服务端 `mine=0`）。现在采集 tick 每秒自己调一次 `KarosArriveIfDue`。

## 断言

- `vertical_slice` **240 → 242 ×2**：
  - 28z 改成「整张盘」（0x39e5/0x39ec 里五座矿都在，目标矿还没归属）；
  - 28z''' 新增「不发请求、隔 2.5 s 收推送，`aGas` 必须涨」；
  - 28z'''' 新增「飞过去但**不发** 0x39e2，服务端自己落地」。
- `persistence_check` **174 → 175**：阶段 43 加「采集中的矿会被重新播报、`aGas` 持续涨」。

## 真机证据

```
[world] karos move role=1 mine=1 status=0 travel=3
[world] karos arrive role=1 mine=1 at=(120,380)
[world] karos collect push role=1 mine=1 gas=500 expired=0     （每秒一条）
[world] karos collect push role=1 mine=1 gas=2950 expired=0
[world] karos collect push role=1 mine=1 gas=0 expired=1
```

截图：`artifacts/karos_plane_fly_20261114.png`（飞机在空中，绿色虚线航迹）、
`artifacts/karos_hud_gas_20261114.png`（`资源：650/3000`，飞机停在青色环里）。
新工具 `tools/frida_karos_mines.py` 直接读 manager（不靠像素）：
`{'targID': 1, 'owner': 1, 'attackerNum': 1, 'aGas': 500, 'ownSec': ...}`。

HUD 那个数字本身也读下来了（`tools/frida_karos_hud.py`：发一次 0x39e6，
然后每秒把 `CCLabelTTF` 里含 `资源` / `x/3000` 的文本打出来——红包广告正好盖在 HUD 上，
这台模拟器一次 `adb exec-out screencap` 又要 40 s，像素卡不到第一手）。这段时间客户端
**一条帧都没发**：

```
t+0.2s 0/3000      ← 还在飞
t+3.7s 50/3000     ← 落地，第一条 0x39ec
t+4.6s 100/3000
t+5.8s 200/3000
...
t+14.1s 600/3000
```

敌方那条始终 `0/3000`；60 s 到点回 `0/3000`。

## 环境坑

1. **`data/pkq.db` 空库 → 客户端黑屏卡 loading**：`role` 表 0 行时 `TK_SceneLoading`
   的 idx 只能到 17（要 18），因为 `cs_item_bag` 在没有角色时走 1 字节错误分支、
   0x2984 那条推送发不出去。补一个有角色的库立刻 `M5 PASS`。以后 `m5_launch.sh`
   跑完 `frida_ui_text.py` 只看到 `TK_SceneLoading` 就先 `sqlite3 data/pkq.db
   "select count(*) from role"`。
2. **战场只有 30 分钟**：窗口一过客户端 tick 停、HUD 不再重画，`toShowTip` 重开图层
   也拿不到新 endTime（要先发 0x39df）。验飞行/采集最好在开图后 5 分钟内做完。
3. 模拟器会自己死掉（`adb wait-for-device` 挂住）；`emulator -avd pkq -writable-system
   -no-snapshot -no-boot-anim -gpu swiftshader_indirect &` 重启后再跑 `m5_launch.sh`
   会自己重装 frida-server / 重做 `adb reverse`。

---

## 2026-11-15 批 5 切片 1：竞技场变成真人对战

`PLAN_B.md` §3 批 5 的第一条判据是「两个账号能互相在竞技场看到/打到」。此前 0x2A31 的
五行是纯造的阶梯（`kArenaNpcs`），第二个账号登录多少次都不会出现在主号的列表里。

## 改动

1. **仓库层**：`Repository::LoadArenaRivals(exclude_role_id)` 一条
   `role LEFT JOIN ger ON ger.role_id = role.id ORDER BY r.id, g.id` 返回
   `ArenaRival{role_id, name, level, pvp_rank, pvp_best_rank, gers[(type_id, level)]}`；
   `Repository::SetRolePvpRank(role_id, rank, best)` 只改两列（离线对手换位用，避免用这台
   机器上的副本整体 `SaveRole` 把它的道具/邮件/任务重写一遍）。
2. **列表（0x2A32）**：`World::PvpListBody` 抽出来当共用体（列表回包和换位后的推送用同一份
   字节），先放真人行——`canFight` 可点的优先、同组按 `|rank - 自己|` 由近到远、再按 id，
   截到 5 行；NPC 只补剩余槽位，**跳过真人已占的名次**（面板不会出现两行同 rank）和
   `canFight` 会拒绝的名次。NPC 行的 `targetRoleID` 改成
   `kArenaSyntheticIdBase = 900001 + i`，于是 0x2A34 里 `target_id < 900001` 就是「真人」。
3. **开打（0x2A34）**：`World::FightRealRival`。status 语义与阶梯行一致（1 ok / 2 名次变了
   / 3 静默 / 4 找不到），扣次数、`20×等级` 奖章、`100×等级` 徽章、0x2784 推次数、
   0x277D/0x27C3 推货币都复用。**区别是对手**：它自己的首发精灵、它自己的等级。
   **向上赢要换位**：赢家占被打者名次、被打者掉到赢家原名次（`best` 是历史最高，不掉），
   被打者通常离线 → 两列 UPDATE；在线 → 内存同步 + 推一帧 0x2A32（这个协议没有只带
   「当前排名」的包，面板的当前排名本来就读列表帧头）。
4. **客户端规则复刻**：`ArenaClientCanFight` 与 `TK_DataPVPManager::canFight @0x1d76488`
   逐分支一致（`own > 15 → target > 10`；`own 7..15 → target ∈ (own-5, own-1)`；
   `own ≤ 6 → target < 7 && ≠ own`），服务端靠它决定谁补位，否则面板会出现点不动的行。
5. **平手不换位**（有意）：`rival->pvp_rank < role->pvp_rank` 才换。两个新号都停在默认
   2000 时互打多少场名次都不动——换位需要两个不同的数字。

## 断言

- `tools/vertical_slice.py` 步骤 20z：先 `login_extra` 记下 `role_uid`/`role_name` 再关掉
  第二个 session；主号 0x2A31 里必须出现那条真人行（name/rank 2000/fightPower > 0）；
  0x2A34 打它 → 回包的敌兵 type/attack/max_hp 与第二个号 `cs_role_info` 的首发精灵一致；
  赢则两边 0x2A31 帧头同时换位。步骤 20（NPC 决斗）改成显式挑一个**人造行**，
  步骤 3d 放成人行可以并列 2000，但人造行的名次必须与真人行不撞、彼此也不撞。
- `tools/persistence_check.py` 阶段 33：库里把两个号改成 1900/2000、把对手首发拉到 40 级
  → 重启 → 对手的列表里出现 1900 的真人行 → 必胜的一场 → 两边 1900↔2000 → SIGKILL
  重启后两边名次仍各自保持。
- 基线：build / self-test / ctest 绿，vs **245 ×2**（vsA18/vsB18，同一库不同账号），
  pc **178**（`/tmp/pkq-check.db` 从零建）。

## 环境坑（本轮唯一的新坑）

**世界循环会被宿主机换页卡住几十秒**，不是死锁：`karos_idle_update` 那条「服务端不需要
请求也会推 0x39ec」的断言一度间歇失败。加了四个相位计时器（`wait` / `batch` / `karos` /
`state` / `rest`）后真相是 `wait` 一个相位就吃了 20.1 s，也就是
`cv_.wait_until(lock, next, ...)` 那一句——而 `next` 只可能在 50 ms 内。`vm.swapusage`
显示 **已用 3.4 GB swap**、`mediaanalysisd` 占 80% CPU，线程被换出后等回来的时间算在
wait 里。所以那是**宿主机的锅**，不是服务端：断言窗口从 8 s×2 放宽到 25 s×2
（`karos_idle_update(timeout=25.0)`，两次都先 drain 再等），并且在 HANDOFF 里提醒
「跑基线时别开模拟器」。诊断用的四个 `HB` 计时器已全部删除。

## 2026-11-15 公会创建：原面板真机闭环（`0x33fb`）

`M24` §7 第 1 条留的欠账是「创建页能开、输入框能输、提交没点通」。这一刀证明了
**服务端一行不用改**，卡点全在真机侧。规格 `M24_GUILD_PLANE.md` §12。

### 卡点一：SDK 红包浮层是原生视图，盖住弹窗中央

- 主城点开 `公会`（`(888,1722)`；`(888,1746)` 点不到）→ `加入公会`
  （`TK_LayerCreateUnionList`，客户端发 0x3409 + 0x33f9）→ `创建公会` `(123,395)`
  → 弹窗出现，但中间被一张红色「幸运红包」图压住。
- 那张图不是 cocos 画的：`adb shell uiautomator dump` 里它是
  `android.R.id.content` 的第 2 个子 `FrameLayout`（`[351,814]-[729,1539]`，窗口坐标
  `top=669`），里面只有一个可点 `ImageView`（`立即领取`），没有关闭按钮。
- 点 `立即领取` 会拉起 `GameSliderBarActivityV2`（用户中心 webview，我们的 stub 回
  `local user center stub`）。**用 `qg_btn_sliderbar_v2_close`（`(540,1069)`）关回来之后，
  客户端 socket 重连了但不会再发 `cs_account_login`**：日志变成一串
  `session 22/23/24… cmd=0x271d`，之后所有点击都不发包（就是 §8 那条老坑的一个新入口）。
- 解决：`tools/frida_hide_sdk_popup.py`，在 UI 线程上对那颗子视图
  `setVisibility(GONE)`（`Java.scheduleOnMainThread` + `Java.retain`）。之后弹窗中央
  露出来：名字框 `(540,1190)`、`钻石 x 300`、`创建` `(470,1400)`
  （右半被「光环助手」浮标盖住，只能点左半）。

### 卡点二：`PKQTEST` 被客户端敏感词表拦掉（20000094）

- 名字填 `PKQTEST`、点 `创建`，服务端一条 `0x33fb` 都没有。真机 hook
  `TK_LayerUnionCreate::onCreateClick @0x1e53f84`（runtime `-0x100000` = `0x1d53f84`）
  跳动，再 hook `FUN_0232a5e4`（text id 取文本的唯一入口）看到它依次问
  `PKQTEST` → `20000094`（`language_zh.ini`：**名字含有敏感字符**）→ 函数早就 return 了。
- 词表在 `xml/dirtyword_new.xb`（AES 流，`reverse/work/decoded_xb/xml/dirtyword_new`
  共 **292,393** 行）：`test` 就是其中一行，所以 `PKQTEST` 必挂；`abc`/`hello`
  里的 `bc`/`l` 也在表里。换成 `pkqunion` 一次过。
- 顺手排除了「按钮没接 CCB」：`assets/ccbfiles/gui_union_creat.ccbi` 的字符串表只有
  `onCreateClick` / `onCloseClick` / `m_pUnionName` / `m_pNeedGold`，选择器就是
  `onCreateClick`；往下是 `TK_UnionManager::cs_family_create @0x1f8fbac`。

### 真机读数

```
[world] family create role=1 guild=1 name=pkqunion pay=diamond
[net] session 48 cmd=0x33fb in=11B -> out=164B
```

- 库：`guild=(1,pkqunion,level 1,owner_role 1,vsh11106)`、`guild_member=(1,1,vsh11106,title 1)`。
- 钻石 `18382 → 18082`（−300），金币 `2614615` 不动 —— 面板发的是 `payWithDiamond=true`
  （`onCreateClick` 只拿 `getNeedGold` 跟钱包比，永远传 `true`）。
- 客户端收到 status 0 之后自己发 `cs_family_worship_limit` 0x3443 / `cs_family_worship_info`
  0x343e（`TK_LayerUnionCreate::onServerMsgRecv` 的 status==0 分支），然后切到
  `TK_LayerUnionMain`：**公会大厅**、底部 `pkqunion`、`成员：1/20`、`等级 0/72800`、
  本区/世界排名 `--`。截图 `artifacts/guild_create_20261115.png`。
- 持久化：`pkill -f "pkq-server --port 12381"` + `bash tools/m5_launch.sh`（约 2 分钟）后，
  客户端加载时自己发 0x3405，服务端回
  `[world] family info role=1 guild=1 name=pkqunion members=1 out=164B`
  （`noUnion=0` 分支），点公会直接进大厅，不再是加入列表。

### 断言与基线

- `vertical_slice` 新增 **28r+**：创建前后各读一次 `cs_role_info` 的钻石（第 10 字段
  `setGold`），断言 `after == before - 300`（以前只看回包行，钱包扣没扣没人管）。
  **245 → 246 ×2**；`persistence_check` 不变（178，阶段 42/43 已覆盖创建→落库→SIGKILL→解散）。
- 本轮唯一的新工具：`tools/frida_hide_sdk_popup.py`。

### 环境提醒

- 基线（build / self-test / ctest / vs / pc）**不要开模拟器**：这一轮开着模拟器跑 vs 时
  `vm.swapusage` 已经 3.4 GB 满，世界 tick 被换页拖到 20 s 级（见上一节）。
- `frida_ui_text.py --nodes` 在主城给 `公会` 算的是 `(889,1599)`，实际可点带在
  `1700–1740`（y 偏约 120）；找坐标信截图 + `uiautomator dump`。

## 2026-11-15 批 5 切片 2：世界聊天（`0x3139` / `0x3140`）

判据按 `PLAN_B.md` §3：「一个账号在世界频道发一条，第二个账号能收到」。反编译给的字面量
（`PM_TalkDataSource`，全在 `reverse/code/readable/PM_TalkDataSource/`）：

- `cs_talk_world 0x3139` = `u8 channel` + `string text`；应答 `0x313a` 只有 `u8 status`
  （`sc_talk_world @0x1cf41c4` 读一个字节，2..6 分支是「重弹上一条 `TK_Message`」，所以
  0 之外没有可用的成功码）。
- `cs_talk_recent_list 0x3140` = `u8 channel`；应答 **`0x3141`** = `u8 channel, u16 n,
  n × PM_TalkMessage`。**这一帧同时就是广播帧**：`sc_talk_recent_list` 只往
  `PM_TalkDataSource+0x20`（世界）/`+0x28`（公会）两个 `CCArray` 里
  `addWorldMessage/addGuildMessage`（各上限 50）。
- `PM_TalkMessage::read @0x1cf48c0` 的字段顺序：`u8 channel, string roleName,
  string familyName, u8 familyTitle, u64 timeStamp, u32 roleID, u8 vip, string message,
  u32 head, u8 isMail, u8 location`。时间戳是 **Unix 秒**（客户端拿去 `localtime` 并与
  `SocketClient::getServerTime()` 相减，`TK_NodeChatInformation::updateTIme` 按
  `%02d:%02d` 打印）；`roleID` 在这个结构里是 u32，不是别处的 u64。

## 改动（服务端）

1. `domain.hpp` 新增 `TalkMessage`；`world.hpp` 新增 `0x3139/0x313a/0x3140/0x3141`、
   频道 1 世界 / 2 公会、`kTalkStatusOk/Empty 2/TooLong 3/BadChannel 4/NoGuild 5`、
   环形缓冲 `kTalkRingSize=20`、`kTalkTextMax=120`（客户端输入框自己限 50 字）。
   历史**不落库**：`std::array<std::deque<TalkMessage>,3> talk_ring_` 只在内存里，
   schema 仍 v34。
2. `OnTalkWorld`：校验频道/空串/超长/公会频道要有公会 → 追加环 → 回 status →
   `PushTalkList(channel)` 置脏位。行里的 `familyName/familyTitle` 取当前公会
   （会长 1 / 成员其它），`head` 发 0（本服没有头像 id，客户端落默认头像）。
3. `OnTalkRecentList`：未知频道回空列表（`u8 channel, u16 0`），已知频道回整个环。
4. `FlushTalkBroadcast()` 在 tick 循环里跑（`PushKarosCollectionTick` 之后）：拿
   `talk_dirty_channel_` → 组一帧 `0x3141` → 有 timed writer 的会话**直接写**（<100 ms，
   对方挂着不动也能看到），其余 `QueuePush` 等下一次请求带走。
   **timed writer 收的是整帧**（`EncodeResponseFrame`），第一版传了裸 payload，客户端当场
   流错位、`cs_talk_world` 一直超时——这是本轮唯一一次自己造的坑。
5. `main.cpp` 的 `write_timed` 改成 `try_to_lock`：回包路径正在写这一帧时，tick 直接放弃
   这一帧（并回落成 `QueuePush`），**绝不阻塞世界 tick**。回包路径本来就在
   `write_lock` 里，`write_all` 不能再取一次（非递归 mutex，第一版这么写直接死锁，
   登录都回不去）。

## 真机（模拟器 pkq）

- `tools/modules/chat.json` 新面板：`[ world ]`(0x3139 世界) / `[ guild ]`(0x3139 公会) /
  `[ history ]`(0x3140)，`0x3141` 按上面 11 个字段解码。`PM_TalkDataSource::PM_TalkDataSource`
  把 `0x3141/0x313a` 注册进 `SocketClient`，所以钩 `sc_talk_recent_list @0x1bf4454` 应该能
  截到内容——**实际一次都没触发**，见下面的坑。
- 真机发一条（`--press world`）：服务端
  `[world] talk channel=1 role=1 len=26 ring=2` + `talk broadcast channel=1 direct=1`，
  截图 `artifacts/chat_panel_world_20261115.png`。
- 另一个账号读环（headless `chatC1`）：`channel=1 rows=2`，
  `chatB1 '' 'hello from chatB'` + `vsh11106 pkqunion 'hello from the real client'`，
  121/121 字节全消费——**真机发的行带公会名，别的账号读得到**。

### 新坑：客户端自己那张世界聊天面板

`PM_TalkDataSource` 的构造会被谁调，反编译里查不到（`createWorldMsgPanel` 没有调用者，
大概率是函数指针/虚函数）。结果：

- 主城那个气泡按钮（设备 `1010,1810`）打开的是 `PM_LayerRoomChatMain`（**语音房**：
  世界频道/本服频道/公会/禁言/系统消息 五个 tab + `选择频道` 数字房 + `创建房间`），
  不是文字世界频道；它不会实例化 `PM_TalkDataSource`。
- 因此 `0x3141` 到了客户端但**没有 handler**（`SocketClient` 查不到注册对象直接丢），
  `TK_LayerChatMain`/`PM_LayerMsgPanel` 也没被创建；这也是 `--expect` 一次没命中的原因。
  等以后要收编原面板时，起点是「让客户端自己 `createWorldMsgPanel`」。
- 顺带踩到：客服图标（设备 `974,1700`，紧挨着聊天气泡上方）打开的是 SDK 的
  `com.qk.plugin.customservice.view.ChatActivity` webview，网络错误页里返回键/返回箭头
  都不管用，只能 Frida `Java.choose(...).finish()` 关掉（`FinishChatActivity` 那 8 行）。
  聊天气泡是 `1010,1810`，别按到 1700。

### 断言与基线

- `vertical_slice` 新增 **29a/29b/29c/29d** 四条（末段）：29a 重建一个公会再发世界消息，
  验回包 status=0、`0x3141` 的 `roleName/roleID/familyName/familyTitle=1/text/timestamp>0/
  head=0/isMail=0/location=0` 全对且整帧消费完；29b 第二个账号登录后先靠
  `cs_talk_recent_list` 回填，再收**自己上线之后**发的行（tick 直写，不用等请求），
  然后它发一条、第一个账号收到；29c 拒绝路径 empty=2 / 频道 9=4 / 200 字节=3 /
  无公会进公会频道=5；29d 解散公会，把库还给下一步（vs 要在同一个 db 上跑第二遍）。
- `Client.call` 的推送缓冲表加上 `0x3141`（它是 tick 直写的，可能插在任何回包前后）；
  新加 `wait_talk_tail()`：**只认「最后一行是我等的那句」的那一帧**，因为自己那条的
  回声和别人的回包谁先到是竞态（第一版在这里 flaky 过一次）。
- **246 → 249 ×2 全绿**，`persistence_check` 178 不变，`--self-test` / `ctest` 全绿。

### 杠杆 1（省真机迭代成本）

- `tools/m5_launch.sh` 收尾自动跑 `tools/frida_hide_sdk_popup.py`（SDK 红包浮层盖住所有
  对话框中部的问题一次性消掉；本轮实测那次它没浮出来，日志是 `candidates hidden: 0`）。
- `tools/coords.json` + `tools/tap_ui.py`：只收录**实测生效**的坐标
  （`main_city.guild (888,1722)`、`guild_panel.create_guild (123,395)`、
  `guild_create_dialog.name_box (540,1190)` / `create_button (470,1400)`、
  `user_center_overlay.close (540,1069)`），`--flow guild_create --text pkqunion --shot x.png`
  一条命令走完建会流程；`--list` 打表。

## 2026-11-15 批 5 切片 3：好友送体力（`0x2db5` / `0x2ddd` / `0x2de0`，schema v35）

先纠正上一轮的口径：**「friend 51 条」是把 `protocol.yaml` 里所有名字带 friend 的命令
（55 条）当成一个系统了**，其中大半是 `PM_FriendshipCamp*`（友谊营地）和
`PM_FriendshipCompetition*`（友谊赛）。真正的好友面板是 `TK_FriendManager` 一个类：
**9 条请求 + 15 个应答/推送**，而送体力闭环只用其中 **3 请求 + 1 推送**。

## 反编译定死的协议

| 命令 | 载荷 | 应答 |
|---|---|---|
| `cs_friend_get_list 0x2db5` | `u8 type`（1 好友 / 2 申请） | `0x2db6` = `u8 type, u16 n, n×PM_FriendRow, u8 今日已领, u8 上限` |
| `cs_friend_send_energy 0x2ddd` | `u32 roleID` | `0x2dde` = `u8 status`（**1 = 成功**，只有它会去读后面的 `u32 roleID`；2/3 是客户端自己的提示） |
| `cs_friend_give_energy 0x2de0` | `u16 n + n×u32 roleID` | `0x2de1` = `u8 status`（**0 = 成功**，1..4 才是错误提示）`, u16 m + m×u32, u8 已领` |
| `cs_friend_give_all_enargy 0x2de3` | 空 | **也是 `0x2de1`**（所以 `ResponseCommandFor` 里要单独映射，vs 的 `reply_cmd` 同样） |
| `cs_friend_send_all_enargy 0x2de5` | 空 | `0x2de6` = `u8 status`（1 有送 / 0 没得送）`, u16 n + n×u32` |
| `sc_friend_send_energy_me 0x2ddf` | **推送，无请求** | `u32 roleID` → 该好友 `canGiveEnergy = 1`（有人送你了） |

`PM_FriendRow` 的 22 个字段（`parseFriend @0x1d722a8`，一个不差）：
`u32 roleID, u8 isMale, u16 level, u8 title, string name, u128 fightPower,
u32 logoutTime, string location, u32 head, u32 matingCoolSecond, u32 monsterTID,
u16 rank, u8 canGiveEnergy, u8 canSendEnergy(2 = 今天送过), u32 sendTime,
u32 beginGold, u32 endGold, u32 beginBadge, u32 endBadge, u16 chapterID,
u32 monsterSkin, u16 titleID`。客户端侧实测（`TK_FriendManager+0x20` 数组）：
`roleID` 在 `+0x18`、`canGiveEnergy` 在 `+0x59`、`canSendEnergy` 在 `+0x5a`，49 行全部
解析成 `0/0` —— 布局对了。

## 改动

1. **「好友」的定义照抄竞技场**：库里每一条别的 `role` 行就是好友
   （`Repository::LoadArenaRivals` 顺手复用），所以这条切片**不做**加好友/申请/同意/
   删除/搜索，`type 2` 直接回空列表。这也是它便宜的原因：不是命令少，是不用做社交关系。
2. **schema v35 `friend_energy(owner_id, day, other_id, sent, pending)`**：每人每天每个
   好友两个标记；今天的送/领次数走已有的 `role_daily`（key 6 = 送、7 = 领），不新表。
   别人的 `pending` 要写进**对方**那一行（对方可能离线），所以只能独立 upsert，
   不能走 `SaveRole`。
3. **领取不改 `sent`**：客户端的 `sc_friend_give_energy` 会把领过的行同时置
   `canSendEnergy = 2`，但那样「谁送过我」就锁死到明天，反送不出去；服务端只清
   `pending`。这是有意的模型选择，vs 30c 里断言住了。
4. **领取不受挂机上限限制**：+5 体力可以溢过 `kEnergyCap`（和 `cs_role_buy_energy`
   一致），否则新角色一出生就是满体力、永远领不到。
5. 送成功时若对方在线，直接推 `0x2ddf`（对方面板不用刷新就知道有人送了）。

## 断言与基线

- `vertical_slice` 新增 **30a–30e** 五条（末段）：列表 22 字段 + 两个计数、
  送出后 `canSend=2` 且重复送/送自己/送不存在的人都按 2/2/3 拒、领取 +5 体力 +
  `canGive=0` + 已领计数 `>=1` + 帧头帧尾全消费、一键领/一键送（含「第二遍是空批次」）、
  重读仍是 `canSend=2`。**249 → 254 ×2 全绿**。
- `persistence_check` 新增**阶段 44** 两条：SIGKILL 之后「已送」还在；一条 pending 只能
  领一次（领完再 SIGKILL 仍是 0），**178 → 180**。
- 顺手把 `persistence_check.SCHEMA_VERSION` 提到 35（阶段 6 靠它判迁移）。
- `--self-test` / `ctest` 全绿。

## 真机（模拟器 pkq，`data/pkq.db` 从 v34 迁到 v35）

- **客户端自己在加载阶段就发 `cs_friend_get_list`**（`TK_SceneLoading::initDataOnFrame`），
  日志 `[world] friend list type=1 role=1 rows=49 claimed=0` + `cmd=0x2db5 in=1B -> out=4102B`
  —— 这条切片在真机上「不用点任何东西」就已经在跑。
- **原面板 `PM_LayerFriend` 能开、能显示**：这个客户端的主城 CCB 里没有绑
  `onFriendClick` 的节点（选择器字符串还在，图没了），点不到，于是新工具
  `tools/frida_open_friend.py` 直接调 `PM_LayerFriend::create(true)` 再
  `scene->addChild(layer, 100, tag)`。截图 `artifacts/friend_real_panel_20261115.png`：
  `好友` 页签、`数量：49/30`、每行头像 + `vsi31038` + `等级:5` + `战斗力：2.11千`，
  全部来自服务端 `0x2db6`。
- **原面板的送/领按钮点不动**（`已赠送` 是标签且被 `写 信` 按钮压在下面），所以能量
  闭环走自建面板 `tools/modules/friend.json`：`[ send ]` → 日志
  `friend send role=1 target=2 status=1 sentToday=0`、客户端自己的 handler 解读
  `<friend_send 5B 01 00 00 00 02 status=1 roleID=2>`（`--expect` PASS）；再 `[ list ]`
  该行变成 `canSend=2`。截图 `artifacts/friend_panel_20261115.png`（面板 + 解码行）。

## 2026-11-15 批 5 切片 5：飞机赛季排行榜（`0x3a01` → `0x3a02`，schema 不变）

## 先定性「排行榜」是哪一张

批 5 的表里只有 `排行榜` 一个词。先在客户端侧查有没有全局榜：主城 CCB
`gui_main_castle.ccbi` 的 selector 里只有 `onBreakUpRankListClick`（放生榜
`PM_LayerBreakUpRank`），`xml/functions` 82 项也没有排行；`assets/ccbfiles` 里
40 张 `*rank*.ccbi` 逐个对到类，全是各系统自己的榜（宝典/竞技场/世界BOSS/飞机/
殿堂/排位赛/8 人赛…）。所以「全局角色排行榜」在这个 APK 里**没有面板**，要做就是
新功能（自建面板），不属于 1:1 复刻。于是选原 UI 里真实存在、入口可达的那张：
飞机战场赛季榜 `PM_LayerKarosRank`（`gui_megawar_rank.ccbi`），入口是公会 → 飞机
报名页 `PM_LayerKarosSign` 的 `排行榜` 按钮（`obj_carlos_apply.ccbi` 有 `onRankClick`）。

## 反编译定死的协议

* `cs_carlos_rank_list 0x3a01` = `u8 season`（1 本赛季 / 2 上赛季）：
  `PM_KarosManager::cs_carlos_rank_list @0x140cb24` 里
  `WriteUINT8(param_2)`，期望 cmd `0x3a02`。
* `0x3a02` 的两个解析器都是同一套：
  `PM_LayerKarosRank::onServerMsgRecv @0x175319c`（面板自己注册）和
  `PM_LayerKarosSign::onServerMsgRecv`（报名页创建面板）。
  读序：`u8 status` → （status 1）`u8 season, u32, u32, u16 n, n × row, 1 × row(自己)`。
* **两个 u32 是标题**：面板拿它们给 `CCString::createWithFormat` 拼
  `YYYY年第N赛季`。有意思的是面板自己的 handler 传的是字面 `0,0`，只有报名页那条
  路径把帧里的两个数转给 `onRankData` —— 所以工具直开时标题永远 `0年第0赛季`，
  上赛季页显示的是 CCB 自带的 `2015年第1赛季` 占位（这一条是拿真机两张图对出来的）。
* `PM_Carlos_RankData::create @0x140ef58` 14 字段：
  `u32 roleID, string name, u8 isMale, u32 head, u8 roleTitle, u16 level, u64 score,
  u32 winCount, u32 failCount, u32 equalCount, u32 rank, u32 serverID,
  u8 planeType, u8 vip`。`PM_NodeKarosRank::setData` 全部用到；`planeType` 走
  `getAirCraftTempleteByID`，0 会解空指针（`M24` §10.2 的同一个坑）。

## 改动

1. `Repository::LoadKarosRankBoard()`：一条 SQL，`karos JOIN role WHERE sign != 0
   ORDER BY damage DESC, role_id`。分数就是 `karos.damage`（`KarosToday` 只重置
   每日挑战/购买次数，`damage` 是累计值）。
2. `World::OnKarosRankList`：本赛季读榜 + 名次；上赛季不落库，回 `n=0` + 自己
   0 分（客户端走自己的空态）。自己那行永远排在最后，未报名时 rank 0。
3. 标题两个 u32 发本地年 + `月/3+1`（季度），只是为了不再印 `0年第0赛季`。
4. `tools/frida_open_karos_rank.py`：GL 线程 `PM_LayerKarosRank::create()` +
   `scene->addChild`，再 `PM_KarosManager::cs_carlos_rank_list(season)`；
   `--season 2` 看空态，`--close` 摘面板。`tools/modules/rank.json` 是自建面板
   那一侧的同一组帧（解码器指向 `PM_Carlos_RankData::create`）。

## 断言与基线

* `vertical_slice`：**254 → 256 ×2**。
  * 31a：助手先报名（0 分），主号重新报名（前面的 0x39ff 把报名取消了）→
    帧头 `status=1 / season=1 / year>=2020 / 1<=seasonNo<=4`、`rank == 1..n`、
    分数非增、自己在榜且与末行一致、助手 0 分在榜、每行 `planeType==1`、整帧读干净。
  * 31b：上赛季 `n=0` + 自己 rank 0 / 积分 0，整帧读干净。
* `persistence_check`：**181 → 182**。阶段 46：SIGKILL 前后名次/积分/年季都一致
  （榜是 DB 读，不是会话内存）。
* 世界聊天那两条没动：29b（`0x3141` delta `n=1`）与 29a 的 `0xFF` 称号断言在同一轮
  256 里仍然 PASS。

## 真机（模拟器 pkq，`data/pkq.db`）

* `frida_karos_send.py --cmd 0x39e8 --body 000000000000000101`（打 mine 1 的 NPC）→
  `[world] karos attack role=1 ... win=1 rounds=6 damage=1143 gold=114 battles=1/3`，
  库 `karos = (1, sign 1, damage 1143)`。
* `frida_open_karos_rank.py` → `[world] karos rank role=1 season=1 rows=1
  self_rank=1 self_score=1143`；客户端自己的 `onServerMsgRecv` 打到（工具日志
  `rank-reply layer=...`）。截图 `artifacts/karos_rank_20261115.png`：
  `本赛历 / 上赛历` 页签、`0年第0赛季`（工具直开，见上）、金牌 + 头像 + `vsh11106`
  + `[1区-1]` + `排名：1` + `积分：1143` + 飞机图标 + `败:0 胜:0 胜率:0%`，
  底部常驻自己那行。
* `--season 2` → `[world] karos rank role=1 season=2 rows=0 self_rank=0
  self_score=0`；截图 `artifacts/karos_rank_last_season_20261115.png`：
  客户端自带空态「没有上个赛季的数据哦！」。

## 2026-12-17 不依赖真机的一刀：`sc_ger_detail` 0x28B1 对上真实属性帧

`TK_GerManager::sc_ger_detail @0x1faf8c0` 调 `readValue @0x1fa3c8c` 读 16 个属性值
（0xb/0xc/7/8/9/10/0xd/0xe/0xf/0x10 是 u16；3/4/5/6/0x1b/100 是 u32，共 44 字节），
再一个 `u16` 行数（每行 `TK_ZItemAttribute::Read` = u8,u8,u32，普通精灵为 0），
最后四个 u32（0x22/0x23/0x31/0x32，共 16 字节）；最小帧 8+44+2+16 = **70 字节**。
之前的服务端发的是「u16 + 整条 copyData + u32」，客户端解析游标全错、`属性` 子页
onlineAttribute 为空。本轮：

* `GerProto::attributes` 解析 `xml/general` 每个 `<general>` 里的嵌套
  `<Atrributes><Attribute Type="N" Value="V"/>`（2387 只精灵，17 种 type）；
  `OnGerDetail` 按 `readValue` 的 u16/u32 规则下发（type 100 客户端除以 1000 后丢弃，
  服务端占位 0）。
* `WriteGerSnapshot` 的 `speed(+0x180)` 改用 table 的 type 27（之前恒 0）。
* `vertical_slice` 第 5 步改成读真实帧：starter 5020 的 type 12=100 / 15=15 / 27=38、
  行数 0、70/70 字节；第 12 步（经验药）改从 `cs_ger_info` 读升级前后等级/经验。
* 基线：build / self-test / ctest 全绿，vs **256 ×2**、persistence_check **182**。

同轮新增 `tools/stub_report.py`：把 `protocol.yaml` + `World::HandleCommand` 的
真实现集与 `/tmp/pkq_srv.log` 的 `[net] cmd=0xXXXX` 命中做差，按命中数排序输出
客户端实际碰到的零值桩（`--no-log` 看静态表，`--json` 落盘）。当前 1254 条带
命令号（123 真实现 / 1131 桩）。

**2026-12-17 环境修复**：模拟器缺的 `system-images/android-31/google_apis/arm64-v8a/
system.img` 已从腾讯 Android SDK 镜像（`mirrors.cloud.tencent.com/AndroidSDK`）取回
（emulator 包升到 37.3.10，旧 `system.img.qcow2` 备份后重建）。`pkq` AVD 启动成功
（`ro.product.cpu.abi=arm64-v8a`，无 houdini），`bash tools/m5_launch.sh` 输出
`M5 PASS (error get=0)` 且日志 `TK_SceneMain::init loading time 1.159094`，客户端进主城、
frida-server 在线。用这次日志跑 `tools/stub_report.py`：256 请求 / 215 个不同 cmd，
**命中桩 174 条**（实现命中 33 条），与预估的「约 201 条」一致——下一刀可按此排序挑桩。


## 2026-12-17 原生 arm64 验收：Q1 扭蛋弹窗 / Q2 副本真战斗

环境：本机 `pkq` arm64 AVD（no houdini）+ `bash tools/m5_launch.sh`（fix28）。基线
build / `--self-test` / `ctest` / vs **256 ×2** / persistence **182** 全绿。

### Q1 扭蛋结果弹窗（客户端 L2b）

- 打开主城「扭蛋」面板（`PM_LayerNewEgg`），点精灵球抽卡「购买1次」（920,1040）
  发出 `0x2ee3 in=5B`；服务端仍是零值桩
  （`[cs_box_shop] 24001` → `out=12B`），因此弹窗不会出现。
- 用 `SocketClient::testResponse` 注入 0x2EE4：完整帧（`testResponse` 自动前置 u16
  长度）为 `[u8 kind=0][u16 2ee4][01][0001][07][139c0001]`，即 `status=1, count=1,
  row: type=7 (精灵魂), value=(5020<<16)|1`（对照 `TK_ShopManager::sc_box_shop`：
  type 7 把 u32 高 16 位当精灵 id、低 16 位当数量；type 1..6 是固定道具 0x4e27 /
  0x4e28 / 0x4e26 / 0x4e25 / 0x4e24 与动态 id）。工具 `tools/frida_box_shop_result.py`。
- 结果：客户端 `PM_LayerNewEgg::onServerMsgRecv` 读 status=1 → `onResetWnd` →
  `PM_LayerCardBoxShow::create(0, 1, true)`；抽卡动画后显示「恭喜主人获得 / 妙蛙种子
  ×2 / 确定」，无 SIGSEGV（`artifacts/box_result_popup_20261217.png`）。服务端
  `cs_box_shop` 0x2EE3 的 handler 仍需后续补（本轮只验客户端解析+弹窗渲染）。

### Q2 副本/冒险真战斗（服务端 bug + 原生 arm64 L2）

- **根因修复**：`PM_LayerAbsolvedIland` 点岛触发 `PM_ChapterInterface::onEntryClicked
  @0x120fe48`，发 `cs_battle_info(0x27DB)` 的 body 是 `u16 type, u16 chapterId`
  （`PM_AbsolvedInterface::cs_battle_info @0x1189c88`）。旧服务端 `OnBattleInfo` 把
  第二字段当 dungeonId（`FindDungeon(1001)` 为空），回 10 字节空章；客户端
  `PM_ChapterInterface::sc_battle_info` 看到应答 type != 请求 type 不更新
  `PM_BattleInfo`，`PM_LayerDungeonUnit` 无副本可画。已改为 `FindStage(chapter_id)`，
  vs 里相关请求改传章节 id（1001 / 硬页 2001），persistence 的 `battle_info_rest`
  增加 chapter_id 参数。
- **入口**：`冒险` 节点仍是空节点（fix28 `allowShow=false`），新增
  `tools/frida_open_chapter.py`：`queryFunctionByType(303)` →
  `PM_AbsolvedInterface::createFunctionDialog @0x1187770` → `scene->addChild`。
  原生 arm64 正常渲染 `PM_LayerAbsolvedIland`（三页章节岛，绿色第1章 6/6）。
- **真机流程**：
  1. 点绿色岛（540,1550）→ `0x27db in=3B out=24B`（章节1001 两条副本）→
     `PM_LayerDungeonUnit` 副本页（阿柏蛇/果然翁 30/30，底部 6/6，
     `artifacts/chapter_dungeon_list_20261217.png`）。
  2. 点阿柏蛇（660,1480）→ 详情弹窗（推荐等级1、消耗体力1、每天30/30、
     通关金币12/经验12、扫荡/决斗）。
  3. 点决斗（744,1476）→ `0x27de in=3B out=271B`，服务端日志
     `[world] battle role=1 dungeon=30001 chapter=1001 win=1 stars=3 exp=12 gold=12
     rounds=2` → 真实战斗场景（第1回合 阿柏蛇 vs 妙蛙种子）→ 胜利结算
     （3星、训练师经验12、金币12，`artifacts/chapter_battle_victory_20261217.png`）。
  4. 点确定（317,1607）→ 回副本页：体力 120→119、阿柏蛇 30/30→29/30，无崩溃。
- 已知缺口：`sc_fight_request` 仍是 mode 0 空动作流，伤害排名显示 0(0%)；本轮只验
  章节地图→副本→战斗→结算→回页，扫荡/星级宝箱/下一章解锁仍由 vs 断言覆盖。


## 2026-12-17 扭蛋 / 宝箱商店（M27 切片 1）

**范围**：`TK_ShopManager` 功能 68 的五条命令从桩换真 handler：
`cs_box_shop_info 0x2EE7→0x2EE8`、`cs_box_get_spirit_equip_count 0x2EEB→0x2EEC`、
`cs_box_free_info 0x2EEF→0x2EF0`、`cs_box_free_open 0x2EF1→0x2EF2`、
`cs_box_shop 0x2EE3→0x2EE4`。规格 `M27_GACHA.md`。

**数据加载**（`Catalog`，无 schema 变更，仍 v35）：
- `xml/shop/box` → `ShopBoxProto{id,cost1,cost10}`（4 行 24001..24004，均 400/4000；
  客户端训练师卡发 24100，表里没有，回退同价）。
- `xml/item/item` → `ItemProto{id,type,star,name}` + `ItemsOfType`，用于装备奖池：
  Type 50..55 精灵装备 / Type 94/95 训练师装备。

**帧布局**（反编译确认）：
- `sc_box_shop_info @0x1f61e60`：`u16 count + {u16 id,u32 cost1,u32 cost10,u8 open,u32 discount,u32 endtime}`。
- `sc_box_get_spirit_equip_count @0x1f62144`：九个 u32 顺序
  `needCallTimes[0],needCallTimes[1],itemID[0],itemCount[0],itemID[1],itemCount[1],needCallTimes[2],itemID[2],itemCount[2]`
  = `1,1,20001,1,20002,1,1,20039,1`。
- `sc_box_free_info @0x1f64e78`：8 u8 = 三层物品/钻石免费已用 + `5,1` 上限。
- `sc_box_shop`/`sc_box_free_open`：`u8 status, u16 count, count×{u8 type,u32 value}`；
  type 6 = 道具 `(id<<16)|count`，type 7 = 精灵 `(id<<16)|count`。
- `cs_box_shop`：`{u32 boxId,u8 mode}`；mode 0 物品单抽 / 1 钻石单抽 / 2 钻石十连 /
  4 物品十连。状态：1 成功 / 2 免费完 / 3 钻石不足 / 4 箱或模式非法 / 5 道具不足。
  `cs_box_free_open`：`{u8 freeId}`，1/2/100 物品免费，11/12/110 钻石免费。

**服务端模型**：三层 = 精灵(24001, 币20001) / 精灵装备(24002, 币20002) /
训练师装备(24100/接受24003, 币20039)。免费计数复用 `role_daily` key **8..13**
（schema v24 已存在），上限 5/1，跨天自动清，成功后 `SaveRole` 落盘。钻石付费额外
记 `kDailySpendDiamond`(145) + `PushTaskChange`。奖池按层/星级/钻石权重自建，排除
`is_light`，池空降级发货币道具；seed = role × day × box × mode × 状态位，确定性可复现。
付费物品抽扣 1/10 个货币道具（`needCallTimes=1`），钻石抽扣 cost1/cost10（400/4000）。

**断言与基线**：
- `vertical_slice` 第 32 节新增 10 条：三卡、九数、初始 `[0,0,0,0,0,0,5,1]`、
  精灵免费 5 次+第 6 次 2、钻石免费 1 次+第 2 次 2、装备两层独立免费、
  无币种 status 5、物品单/十抽、钻石单/十抽、钻石不足 status 3 与未知箱/模式 4。
- `persistence_check` 新增 phase 47：免费计数、免费抽到的精灵（ger +2）、付费物品抽
  （扣 20039 / 奖励装备入包）跨 SIGKILL 全保留。
- 全量基线：build / `--self-test` / `ctest 1/1` 全绿；`vertical_slice` **266 ×2**
  同一 db 两账号全绿；`persistence_check` **183** 全绿。

**踩到的坑**：`vertical_slice` 第 32 节末条最初假设钻石从 5000 起算，但账号先前已有
3772 钻，导致「单抽后剩 600」断言失败；改为动态用十连把余额压到 <4000 再验单抽
status 3（同轮去重一行重复赋值 `reward.spirit = true`）。

**下一步**：①真机 L2 验原面板三卡+免费按钮；②`cs_box_item` 0x2EE1 /
`cs_box_item_multi` 0x2EED / `cs_box_shopboxdtl` 0x2EF4；③其余高命中桩按
`stub_report.py` 排序推进。


### 2026-12-17 补查：扭蛋概率不在客户端资产里

复查结论：`decoded_xb/` 1033 张表全扫过（APK `assets/xml` 也正好 1033 个 `.xb`），
没有 `shop/box` 概率/权重列；`xml/shop/box` 仅 `id/cost1/cost10` 四行。
`new_summon`/`new_summon2` 只有三卡贴图/动画资源；`happyland/general`（ger_weight）
与 `happyland/ball`（ball_probability）是捕捉乐园刷新权重/球捕捉系数，不是扭蛋；
`candy_weight`、`item/RandomCombine` 也不相关。

客户端存在概率公示接口但数据由服务端给：`PM_RateManager`
`cs_rate_info 0x5B69 → 0x5B6B`、`cs_rate_class 0x5B6C → 0x5B6F`、
`cs_rate_search 0x5B70 → 0x5B71`；`sc_rate_class` 行内是 `u16 probability`
（`PM_NodeRateItemUnit::onResetWnd` 按 `prob*0.01` 显示百分比）和 `u8` 类型
（1 道具 / 其它精灵）。主城 `PM_NodeRateEntrance` 只是请求按钮。
没有官方服、历史抓包或老服务端配置时无法恢复原版精确概率；当前只能保留自建权重。


## 2026-12-17 A1 扭蛋面板真实闭环（ARM64 清单第 1 项）

**结论**：主城 `(428,970)` 原入口打开 `PM_LayerNewEgg`，全程连真服务端（12381，
新二进制）通过原面板点击完成三卡、免费次数、物品/钻石单抽/十连、结果弹窗、顶栏/
背包即时刷新与重启保留；`ARM64_CHECKLIST.md` A1 已勾掉。

**真机验收步骤与证据**：

1. **面板与免费次数**：主城 tap `(428,970)` 打开 `PM_LayerNewEgg`，客户端实发
   `0x2EE7/0x2EEF/0x2EEB`；节点树三 tab 在 `(202,450)/(540,450)/(878,450)`，三卡
   `24001/24002/24100` 与 `400/4000` 价格、免费次数 `[0,0,0,0,0,0,5,1]` 正常展示
   （`artifacts/egg_panel_20261217.png`）。
2. **单抽/免费/入包**：点卡1 精灵球单抽 `(918,1019)`（原按钮 `(920,1040)`）播放
   原动画并弹 `PM_LayerCardBoxShow`「恭喜主人获得」`(540,2034)`，精灵入包
   （`artifacts/egg_single_card_20261217.png`，当次如闪电鸟 exp 14097）。物品免费抽
   5 次把 `role_daily` key8 推至 5，第 6 次 status 2；钻石免费（id=11）key9=1，
   reward type 7。
3. **付费物品抽与顶栏刷新**：用测试邮件（`frida_module_host.py --module mail
   --fire f004:f005:...` 造邮件、`--fire 2c8e:2c8f:<mailId u64 hex>` 领取）给 role 1
   补 20001 ×11；卡1 物品单抽 11→10、十连 10→0，顶栏道具位当场 0、十连弹出 10 只
   精灵（`artifacts/egg_item_ten_popup_20261217.png`、
   `artifacts/egg_item_drained_20261217.png`）。
4. **三卡与钻石抽**：卡1 钻石单抽 mode=1 扣 400（18082→17682，同步累加
   `role_daily` key2=kDailySpendDiamond 为 400）、十连 mode=2 扣 4000；卡2 免费
   （id=12，key11=1）与付费单抽（box=24002 mode=1 扣 400）；卡3 免费（id=110，
   key13=1）与付费单抽（box=24100 mode=1 扣 400）；卡1 最后钻石十连 12882→8882 并弹
   10 只精灵（`artifacts/egg_diamond_ten_popup_20261217.png`）。
5. **重启保留**：`pkill -f "pkq-server --port 12381"` + 当前二进制重启 + 客户端冷启动
   （`m5_launch.sh` M5 PASS）后打开原面板：tab0/1/2 免费计数保持（物品免费 5 次 /
   钻石免费已用，见 `artifacts/egg_final_restart_tab{0,1,2}_20261217.png`）；DB
   `ger` 50 条、item 15618/15714/16623/16716 各 1 保留；背包精灵页显示 50 只
   （`artifacts/bag_spirits_after_restart_20261217.png`），装备页可见粒子手套/精灵王
   手表（`artifacts/bag_trainer_equip_20261217.png`）。
6. **修复回归**：补 1 个精灵球单抽耗到 0，日志出现
   `[net] session 1 pre-push cmd=0x297b out=10B`、`pre-push cmd=0x28ea out=88B`；
   面板顶栏即时 0、背包道具页无 x0 幽灵行（`artifacts/bag_after_delete_notify_20261217.png`）；
   打开背包精灵页显示 51→52 且新抽到的精灵带「新」标（`artifacts/bag_spirits_after_pull_20261217.png`）。

**本轮修复**：

- `Repository::SaveItems`：先删 role 已不存在的 `item_id` 行再 upsert，避免栈耗到 0
  后重启被 `LoadItems` 复活。
- 道具耗空改发 `0x297b sc_item_delete_notify`（`ItemManager::sc_item_delete_notify
  @0x1dadd68` → `removeItemByUID`），不再发 `0x2976` 造成零计数幽灵行。
- 新增 `World::QueueStatePush(..., pre_push)` 与 `PushGersNew`：0x2976/0x297b/0x2975/
  0x27c3/0x4e8c/0x28ea 都在回包前入队，回包触发面板重绘时客户端状态已更新；新精灵走
  `0x28ea sc_ger_new_list`（`u16 count + count × (u64 uid + 31 字段)`）。
- 测试：`vertical_slice` 第 32 节新增 3 条断言（共 13 条）→ **269 ×2** 全绿；
  `persistence_check` phase 47 加二次付费训练师装备抽把栈耗到 0 且跨 SIGKILL 仍 0
  （**183** 全绿）；build / `--self-test` / ctest 全绿。

**终态数据（`data/pkq.db`）**：role 1 `vsh11106` diamond 8882 / gold 2614741 /
`ger` 52 / item 15618、15714、16623、16716 各 1（20001 无行）/ `role_daily`
day 20261217 key2=9200、key8=5、key9=1、key11=1、key13=1；测试邮件 17/18 已领取删净。


## 2026-12-17 A2 副本扫荡真机闭环（ARM64 清单第 2 项）

**结论**：`PM_LayerDungeonUnit` → 阿柏蛇详情 → `扫荡` → 原 `TK_LayerSweep` 弹窗，
走真 `cs_battle_dungeon_raids 0x27E6 → 0x27E7`，3★ 副本 30001 成功扣体力/次数并领奖，
服务端重启 + 客户端冷启动后次数与体力保留；`ARM64_CHECKLIST.md` A2 已勾掉。

**开工基线**：build / `--self-test` / ctest 全绿；`vertical_slice` **269 ×2** 同库
两账号 / `persistence_check` **183 ×2** 全绿（改代码前）。

**真机路径与证据**：

1. 主城 303「冒险」入口仍是 A7 欠账，用 `tools/frida_open_chapter.py` 直开原
   `PM_LayerAbsolvedIland` → 点绿岛 `(540,1550)` 发 `0x27db in=3B out=24B` →
   `PM_LayerDungeonUnit`；`frida_open_chapter.py --close` 摘掉注入层后才能点列表 →
   点阿柏蛇 `(660,1480)` 开 `PM_LayerDoungenDetail`（29/30、消耗体力 1、按钮
   `扫荡 (346,1454)` / `决斗 (744,1454)`）。
2. 点 `扫荡` 弹原确认框「训练师是否要对当前关卡进行一键扫荡」；`确定` 中心被
   「光球助手」浮标遮住，先关掉误触的加速器面板，点按钮左侧 `(470,1430)` 才生效
   （`artifacts/dungeon_sweep_confirm_20261217.png`）。
3. 修复前旧二进制先扫了一次：`0x27e6 in=2B -> out=24B`，`[world] raid role=1
   dungeon=30001 energy=1 exp=12 gold=12`，弹 `TK_LayerSweep`「扫荡完成」并显示
   `训练师经验*12 / 金币*12`；顶栏体力 120→119、DB gold 2614741→2614753、
   `dungeon_attempt.used` 1→2，详情变 28/30。冷启动后（约 2 分钟）体力照 6 分钟
   回体已回到 120，次数保持 28/30。
4. 修复后用当前二进制再次真机（`artifacts/dungeon_sweep_done_20261217.png`）：
   日志 `[net] session 1 cmd=0x27e6 in=2B -> out=26B`，回包前依次
   `pre-push cmd=0x277d out=16B` / `0x277f out=4B` / `0x27c3 out=4B` /
   `0x2782 out=6B`；弹窗显示同款两项奖励，顶栏体力 120→119 当场刷新；
   DB `gold 2614765`、`dungeon_attempt.used=3`；关闭弹窗重开详情显示 **27/30**
   （`artifacts/dungeon_sweep_after_20261217.png`）。
5. **重启保留**：`pkill -f "pkq-server --port 12381"` + `m5_launch.sh` 冷启动后重走
   章节岛 → 阿柏蛇详情，仍为 **27/30 与 119/120**，DB energy 119 / gold 2614765 /
   attempt used=3 不变（`artifacts/dungeon_sweep_after_restart_20261217.png`）。
6. **3★ 门槛**：客户端 `PM_LayerDoungenDetail::onResetWnd` 只在
   `TK_DungeonData::getBestScore == 3` 时显示扫荡控件；协议侧由
   `vertical_slice` 10i「a dungeon that is not three-star cannot be swept」断言
   返回 4 覆盖（当前库内可进副本均已 3★，真机点的是 30001 3★）。

**本轮修复（`81a6e0c`）**：

- `p_reward` 实际有第三张列表：`u16 n3 + n3 × {u16 typeID, u16 level, u16 star}`，
  `PM_LayerDungeonUnit::onSetReward @0x149b2dc` 与
  `TK_NetStructFight::sc_fight_reward @0x1e9ae5c` 都会在 trailer 前读它；旧服务端
  漏发 2 字节，靠 `SerBuffer::ReadUINT16/UINT32` 越界返回 false 才没崩，trailer 读到
  未初始化栈值。已给扫荡与战斗结算包体都补 `u16 0`（ger rows）。
- `sc_battle_dungeon_raids` 的 `u8` 不是「扣掉的体力」而是**每日次数扣减**：客户端把它
  从 `TK_DungeonData.leftTime` 与 `PM_DungeonInfo.restTimes` 里减，体力由服务端扣并
  经 `0x2782` 推给顶栏。改为固定发 1（原发 `energy_cost`，costenergy≠1 的副本会错）。
- `PushEnergy` 增加 `pre_push`，扫荡的 `PushCurrency/PushEnergy` 改为回包前入队，
  保证 `TK_LayerSweep::init` 与顶栏看到新体力/金币。
- `vertical_slice` 的 `challenge()` 解析补第三张列表；10i 扫荡断言改读三张列表并加
  「the sweep p_reward carries three lists and consumes the whole frame」→ **270 ×2**；
  `persistence_check` 仍 **183 ×2**。

**终态数据（`data/pkq.db`）**：role 1 `vsh11106` energy 119 / gold 2614765 /
diamond 8882 / `dungeon_attempt` 30001 day 20261217 used=3 reset=0；其余 A1 终态不变。


## 2026-12-17 A3 星级宝箱真机闭环（ARM64 清单第 3 项）

**结论**：`PM_LayerDungeonUnit` 底部 `PM_NodeChapterReward` 宝箱 → 原预览弹窗 →
领取 → 原奖励飘字与宝箱图标变灰，走真 `cs_battle_star_reward 0x27E9 → 0x27EA`；
重领按钮禁用「已领取」且服务端拒绝；服务端重启 + 客户端冷启动后宝箱仍空箱、状态
保持。`ARM64_CHECKLIST.md` A3 已勾掉。

**开工基线**：build / `--self-test` / ctest 全绿；`vertical_slice` **270 ×2** 同库
两账号 / `persistence_check` **183 ×2** 全绿（改代码前）。

**真机路径与证据**：

1. `m5_launch.sh` 冷启动 → `frida_open_chapter.py` 直开章节岛 → 点绿岛 `(540,1550)`
   发 `0x27db in=3B out=24B` 建 `PM_LayerDungeonUnit` → `--close` 摘注入层。底部
   `PM_NodeChapterReward` 位于 `(969,2063)`（`frida_ui_text --nodes` 可见三项菜单
   坐标 356/660/969；当前章节 1001 只显示 1 个箱子），点开原预览
   `artifacts/star_box_preview_20261217.png`：标题「6星关卡宝箱」，奖励
   金币*10.00千 / 徽章*100 / 钻石*100 / 装备神石*3，按钮「领取」`(540,1381)` 右半被
   「光球助手」遮住。
2. 点领取左半 `(440,1381)`：服务端日志
   `[world] star reward role=1 chapter=1001 box=1 coin=10000 gold=100 items=1`、
   `cmd=0x27e9 in=4B -> out=36B`，回包前依次
   `pre-push 0x2975 out=48B` / `0x277d out=16B` / `0x277f out=4B` / `0x27c3 out=4B`。
   客户端当场飘四条「获得徽章*100 / 获得金币*10000 / 获得钻石*100 /
   获得装备神石*3」，底部宝箱图标变打开空箱，顶栏钻石 `8882 → 8982`、金币
   `2.61百万 → 2.62百万`（`artifacts/star_box_claimed_20261217.png`）；DB
   `chapter_reward(1,1001,claimed=1,boss_claimed=0)`、role
   `gold=2624765 / diamond=8982 / badge=1920`、`item 20002=3`。
3. 再点同一宝箱：原预览弹窗按钮显示禁用「已领取」，不重发 `0x27e9`，DB/货币不变
   （`artifacts/star_box_claimed_again_20261217.png`）；服务端直接重领回 `status 2`
   仍由 vs 10d「a second claim is refused」断言覆盖。
4. **重启保留**：`pkill -f "pkq-server --port 12381"` + 新 build 重启 + `m5_launch.sh`
   冷启动 → 直开章节岛进 `PM_LayerDungeonUnit`：宝箱图标保持打开空箱、顶栏
   `2.62百万 / 8982`，点开仍「已领取」
   （`artifacts/star_box_after_restart_20261217.png`）；DB 不变。
   （首次重启曾发现宝箱图标复原，定位到 `cs_battle_info` 的 `starRewarded` 硬编码 0，
   修复后二次重启复验通过。）

**本轮修复（`196feac`）**：

- 0x27EA 的真实处理方是 `PM_LayerDungeonUnit::onServerMsgRecv case 0x27ea
  @0x159e85c`（`PM_ChapterInterface::sc_battle_star_reward @0x12101cc` 未挂到该号）：
  帧为 `u8 status`，成功时 `u16 领后 rewardState 位图` + `u16 行数` +
  行数 × `p_reward_info2`；客户端先用位图 `setStarRewarded` 再刷新 `PM_NodeChapterReward`
  图标。旧服务端回 `status + chapterId` 且漏行数，客户端会把 `coin` 低 16 位当行数。
  现回 `status 1 + role->ChapterRewardState(chapter_id) + u16 1 + p_reward_info2`。
- `World::OnBattleInfo` 末尾 `starRewarded` 从硬编码 0 改为
  `role->ChapterRewardState(chapter->id)`；否则新进 `PM_LayerDungeonUnit` 时
  `PM_BattleInfo` 被 0 覆盖，刚领的宝箱图标复原。
- 领取的 `PushItems` / `PushCurrency` 改为回包前 `pre_push=true`
  （`0x2975` 新堆叠 + `0x277d/0x277f/0x27c3` 货币），顶栏与背包当场刷新。
- 测试：`vertical_slice` 10d 改读新帧（位图/行数/多块解析 + 整帧消费）并新增
  `cs_battle_info carries the post-claim starRewarded bitmask` → **271 ×2**；
  `persistence_check` 阶段 5 重启后加查 `battle_info starRewarded == 1` → 183 不变。

**终态数据（`data/pkq.db`）**：role 1 `vsh11106` energy 120 / gold 2624765 /
diamond 8982 / badge 1920 / `chapter_reward(1,1001,claimed=1,boss_claimed=0)` /
item 20002=3；`dungeon_attempt` 30001 used=3 及其余 A1/A2 终态不变。

## 2026-12-17 A4 章节 Boss 宝箱真机闭环（ARM64 清单第 4 项）

**结论**：章节岛的 Boss 宝箱 `PM_NodeAbsolvedIland` → 原 `PM_LayerBossBoxDetail`
预览（本章最终 Boss 果然翁 7★）→ 点「领取」→ 原奖励飘字与宝箱变空箱，走真
`cs_battle_obtain_boss_reward 0x27F1 → 0x27F2`；重领只显示「已领取」且不重发；
服务端重启 + 客户端冷启动后状态保持。`ARM64_CHECKLIST.md` A4 已勾掉。

**开工基线**：build / `--self-test` / ctest 全绿；`vertical_slice` **271 ×2** /
`persistence_check` **183 ×2** 全绿（改代码前）；代码+测试修复后复跑同样全绿。

**真机路径与证据**：

1. 服务端先用当前 build 重启（`pkill -f "pkq-server --port 12381"` 后拉起，日志
   `/tmp/pkq_server_a4.log`）；`m5_launch.sh` 冷启动到主城 →
   `frida_open_chapter.py` 直开章节岛。`frida_ui_text.py --nodes --depth 25`
   显示绿岛 `PM_NodeAbsolvedIland` 下两个菜单：岛本体 `(540,1703)` 和 Boss 宝箱
   `(719,1628)`（浅层默认 depth 12 会截掉后者）。
2. 点宝箱 `(719,1628)` 打开 `PM_LayerBossBoxDetail`：标题「本章最终boss：果然翁」/
   7 星 / 「推荐等级：1」/「击败它可获得以下奖励：」，奖励格 金币 500.00千、
   牧神的芦笛/面具/铁甲/山羊角/图腾/黄金之心、木材×60、石头×60（
   `artifacts/boss_box_detail_20261217.png`）。注意 `frida_open_chapter` 注入岛层
   z=100 会盖住客户端 z=2 的详情层（UI 树可见、截图看不到），用 frida 调
   `CCNode::setZOrder @0x1f2b0d0` 把岛层降到 1 后详情可见；此步没有注入任何回包。
3. 状态 4 时详情按钮是「领取」`(545,1562)`，点左半 `(490,1560)` 避开光球助手：
   服务端日志 `[world] boss reward role=1 chapter=1001 dungeon=30002 coin=500000
   gold=0 items=8`、`cmd=0x27f1 in=5B -> out=88B`，回包前 pre-push
   `0x2975 out=324B` / `0x2976 out=14B` / `0x277d out=16B` / `0x277f out=4B` /
   `0x27c3 out=4B`。屏幕飘「获得金币*500000」「获得牧神的芦笛*1」…「获得木材*60 /
   石头*60」共 9 行，绿岛宝箱图标当场变空箱（`artifacts/boss_box_claimed_popup_
   20261217.png`）；DB `chapter_reward(1,1001,claimed=1,boss_claimed=1)`、role
   gold `2624765→3124765`、item `10313..10318=1`、`20072 10000→10060`、
   `20073 0→60`。
4. 再点宝箱 `(719,1628)`：详情只显示「已领取」，不重发 `0x27f1`，DB/货币不变
   （`artifacts/boss_box_claimed_detail_20261217.png`）；服务端直接重领回
   `status 2` 由 vs 10e「a second boss claim is refused」覆盖。
5. **重启保留**：`pkill` 服务端 + 新 build 重启（`/tmp/pkq_server_a4_restart.log`）+
   `m5_launch.sh` 冷启动后主城顶栏 `3.12百万 / 8982 / 1920 / 120/120`
   （`artifacts/boss_box_after_restart_main_20261217.png`）；日志
   `cmd=0x27d9 in=0B -> out=165B`；再 `frida_open_chapter.py` 直开章节岛点宝箱仍
   「已领取」且无新 `0x27f1`（`artifacts/boss_box_after_restart_20261217.png`），
   DB 不变。

**本轮修复（`9fdbbe9`）**：

- `sc_battle_progress` 最后一字节 `hasBossReward` 不是 bool，而是
  `PM_ChapterRewardState+0x1e` 被原样写入 `setBossBoxState` 的状态码：
  4 = boss 已通关可领（`PM_LayerBossBoxDetail` 的领取回调启用）、5 = 已领（空箱/
  「已领取」）、6 = 未通关/未就绪。旧发 `1/0` 使岛宝箱走默认态、详情直接显示
  「已领取」且无领取回调。改为按通关/已领发 4/5/6。
- 0x27F2 真实布局（`PM_AbsolvedInterface::sc_battle_obtain_boss_reward @0x1189d6c` 与
  `PM_NodeAbsolvedIland::onServerMsgRecv case 0x27f2 @0x1a2d284`）是
  `u8 status + u8 flag + u16 chapterId + u16 dungeonId + u16 rewardRows +
  rewardRows × TK_RewardData/p_reward_info2`。旧回包没有行数和奖励行，客户端会把
  帧外数据当行数；现回 1 行 `coin=500000 + 8 个 item 行`。
- 领取的 `PushItems`/`PushCurrency` 改为回包前 `pre_push=true`（`0x2975` 新堆叠、
  `0x2976` 已有堆叠数量、货币帧），岛/副本面板与顶栏当场刷新。
- 测试：`vertical_slice` 10e 改状态 4→5 并解析完整 0x27F2（行数、p_reward_info2、
  8 个 item、整帧消费）；阶段早期进度断言改 6/4；`persistence_check` 阶段 5 同步
  状态 4→5 与奖励行断言。断言数不变 → **vs 271 ×2 / pc 183**。

**终态数据（`data/pkq.db`）**：role 1 `vsh11106` energy 120 / gold 3124765 /
diamond 8982 / badge 1920 / `chapter_reward(1,1001,claimed=1,boss_claimed=1)` /
item 20002=3、15618/15714/16623/16716 各 1、10313–10318 各 1、20072=10060、
20073=60；`dungeon_attempt` 30001 used=3 及其余 A1/A2/A3 终态不变。



## 2026-12-17 A6 真战斗动作流 / 伤害排名真机闭环（ARM64 清单第 6 项）

**结论**：`sc_fight_request` 不再是 mode 0 空动作流。`WriteStructDatas` 现在写
2 个单位（我方 slot=1 / 敌方 slot=0xFF，末尾 u64 `+0x40` 填双方真实总伤害；
`+0x48 harm` 恒 0），并按 `BattleResult.log` 重建动作流：回合标记 `10`、攻击
`21`、受击 `51` + 负 HP delta（走 `+0x20` 有符号变长，致命 flags `0x30`），末尾
`win`。真机从章节地图打 30001，战斗场景按回合播放攻击/受击并驱动 HP 条，结算页
显示 `妙蛙种子 288 (100.0%)`（旧为 `0 (0%)`），3星 / 训练师经验12 / 金币12，
无 SIGSEGV/SIGABRT。`ARM64_CHECKLIST.md` A6 已勾掉。

**开工基线**：build / `--self-test` / ctest 全绿；`vertical_slice` **271 ×2** /
`persistence_check` **183** 全绿（改代码前旧二进制）。

**协议与反编译依据**：

- `TK_NetStructFight::structDatas @0x1e9b334`：先读 `u16 count`，每个单位 62 字节
  wire（uid/type/slot/hp/maxHp/attack/speed/pos/pos2/camp/2×u8/harm(u32)/
  extra(u64)→`+0x40`；`+0x48` 是 harm 槽，`==1` 被清零；非 0 会让
  `TK_GerManager::getGerRealNameWithType` 读非法特效崩溃）。之后 `u32 actionCount`
  + `actionCount` 个变长动作 + `u8 win`（`sc_fight+0x19`）。
- 动作 wire：`u16 actionID` + `u8 control1`（bit7 负目标，bits2..6 |target|，
  bit1 ext 字节，bit0 u16 flags）+ `u8 control2`（bits6..7 `+0x10` 块，bits3..5
  `+0x20` 有符号 varint，bits0..2 `+0x28` varint）+ 可选块。符号 varint 用二补码
  大端（`complete64BitCode` 语义，长度选择符 0..7 → 0..8 字节）。
- `TK_SceneGame::intertFighterInteam @0x1f3f968` / `intertEnFighterInteam
  @0x1f3fa68` 按 `*(long*)(fighter+0x40)` 插入排序并累加；`delayOver` 把它作为
  `showHarm(..., total)` / `showHarm2(..., total)` 的第三参，`showHarm` 再调
  `PM_NodeGerHarmPercent::create(fighter, total, 0)`；`init` 用
  `extra*100/total` 生成 `PM_NodeGerHarmPercent` 的滚动百分比。

**真机路径与证据**：

1. `pkill -f "pkq-server --port 12381"` → 当前 build 重新拉起（日志
   `/tmp/pkq_12381.log`）；`m5_launch.sh` 冷启动到主城（`M5 PASS (error get=0)`）。
2. `frida_open_chapter.py` 直开章节岛 → 绿岛 `(540,1550)` →
   `frida_open_chapter.py --close` → 阿柏蛇详情（`(660,1480)`）→
   `frida_ui_text.py` 给出 `决斗 tap=(744,1454)`，点它发 `0x27de in=3B out=255B`
   （`[world] battle role=1 dungeon=30001 ... seed=4294967298 win=1 stars=3 exp=12
   gold=12 rounds=2 hp=1458/1459`）。
3. 现场：第 1 回合场景（`artifacts/a6_fight_round1_20261217.png`）→ 攻击/受击
   动作（`artifacts/a6_fight_action_20261217.png`）→ 胜利结算
   `妙蛙种子 288 (100.0%)`、3星、训练师经验12、金币12
   （`artifacts/a6_result_rank_20261217.png`）。无 Fatal/SIGABRT/SIGSEGV。
4. 战斗写库：`battle_log` role 1 seed 4294967298 / 4294967299；`dungeon_attempt`
   30001 `used=3→5`；role gold `3124765→3124789`、energy 120→119。
   结算页用 frida UI 树确认 `PM_NodeGerHarmPercent` 文本为 `288  (100.0%)`。

**测试改动**：

- `tools/vertical_slice.py`：新增 `read_fight_action` / `read_fight_actions` 变长解码器；
  `challenge` / `dojang_fight` / `pvp_fight` / `dragon_attack` / `karos_attack` 全部
  改用解码器；断言从旧的 `3 单位 + actions==0` 改为 `2 单位`、`actions>=4`、首动作
  为回合标记10、含 `{10,21,51}`、受击 flags 带 `0x20`、`extra == -sum(hp_delta)`
  以及 HP 对账。
- `tools/persistence_check.py`：同步引入 `read_fight_actions`，更新武道馆、竞技场、
  龙穴攻击的帧解析/断言。
- 基线复核：build / `--self-test` / ctest 全绿；`vertical_slice` 271 checks ×2 全
  PASS；`persistence_check` 183 checks 全 PASS。


## 2026-12-18 A5 下一章解锁 / 切页真机闭环（ARM64 清单第 5 项）

**结论**：`sc_battle_progress` 旧实现每章一行、缺失末尾 `u8` 页提示，客户端每页只能
匹配一条 `PM_ChapterProgress`；下一章被写成一个 `dungeonId=0` 的额外行，导致章节岛
不刷新、新章点不进。改为**每页一行 frontier** + 末尾 `u8 0`（保持玩家当前页签），
奖励列表独立按全部有星章节聚合；真机清完 30001/30002 后章节岛即时解锁第2章，困难
页签独立，重启冷启动保持；恢复验收前 db 后显示第5/6章 24/24、第7章 0/30。
`ARM64_CHECKLIST.md` A5 已勾掉。

**开工基线**：build / `--self-test` / ctest 全绿；改代码前 `vertical_slice` **271
×2** / `persistence_check` **183**，改后 **272 ×2 / 184** 全绿。

**协议与反编译依据**：

- `PM_AbsolvedInterface::sc_battle_progress @0x0128b0d8` 在三段列表后还读一个
  `u8`：`1` 调 `setCurrentType(1)`（普通页），`2` 调 `setCurrentType(4)`（群岛页），
  其他（含 0）保持当前页签。客户端所有 `cs_battle_*` 的 `type` 是页 id
  （1 普通 / 2 困难 / 4 群岛）。
- `PM_ChapterProgress`（`{u8 type, u16 dungeonId@0x1a, u16 chapterId@0x1c,
  u16 dungeonCount@0x1e}`）是**每页一个前沿**：`PM_AbsolvedInterface::
  getChapterProgressByType` 按 `type` 过滤，`PM_NodeAbsolvedIland::setObject` 比较
  `progress.chapterId` 与章节 id 决定 `尚未解放/未到达`，`PM_LayerDungeonUnit::
  toFight @0x159da64` 胜利后比较 `progress.dungeonId <= clickedDungeonId` 把本地
  frontier 推到 `clickedId+1` 或下一章第一个副本。
- 旧实现 `OnBattleProgress` 为每个有进度章节发一行、并额外补 `chapter2 dungeonId=0`
  一行；因为 `getChapterProgressByType` 只取第一条匹配，章节岛始终停在第 1 章。
  新实现每页只发一条前沿行：`chapterId` = 下一个已解锁未通关副本所属章，
  `dungeonId` = 该副本，`dungeonCount` = 该章已通关数；整页清完发
  `last_dungeon_id + 1` + 末章 id；`reward` 列表单独遍历全部有星章节聚合
  `{chapterId, totalStars, rewardState, bossState}`；末尾 `WriteU8(0)`。

**真机路径与证据**：

1. 备份 `data/pkq.db` 后清空 role 1 的 `dungeon_clear` / `chapter_reward` /
   `dungeon_attempt` 并置 `highest_stage=0`；当前 build 重启 12381，`m5_launch.sh`
   冷启动（`M5 PASS (error get=0)`）。
2. `frida_open_chapter.py` 辅助直开章节岛，点第1章绿岛 `(540,1703)` →
   `cs_battle_info(1,1001)`；进副本层点阿柏蛇 `(660,1480)` → 详情点「挑战」
   `(548,1454)`（决斗/扫荡不触发战斗）→ 结算确认 `(320,1600)`；再点果然翁 `(200,850)`
   → 挑战 → 结算。服务端日志：
   `[world] battle role=1 dungeon=30001 chapter=1001 seed=4294967298 win=1 stars=3
   exp=12 gold=12 rounds=2 hp=1458/1459` 与 `dungeon=30002 ... seed=4294967299`；
   地牢节点由 30/30 变 29/30、体力 120→119，DB `dungeon_clear` 出现 30001/30002
   各 3 星，`highest_stage=1`。
3. 重开章节岛（本地 frontier 已由 `toFight` 推进）：第1章 `[普通]妖精世界 6/6`、
   第2章 `[普通]海洋漂流 0/6`、第3章起 `尚未解放/未到达`；切困难页签 `(967,332)`
   显示第1章 `[困难]妖精世界 0/30`、第2章未解放，切回普通状态保持；点第2章节点
   `(540,1095)` 发 `0x27db`（`cs_battle_info(1,1002) out=24B`），副本层显示自己的
   两只副本（皮宝宝 30/30、叉字蝠 30/30）。截图
   `artifacts/a5_after_chapter1_complete_island_20261218.png`、
   `a5_hard_tab_20261218.png`、`a5_normal_after_ch1_20261218.png`、
   `a5_ch2_dungeons_20261218.png`。
4. 重启 12381（保留临时测试 db）+ `m5_launch.sh` 冷启动：重开章节岛仍显示第1章
   6/6、第2章 0/6，日志 `0x27d9 out=39B`（3 行 frontier + 2 满星 + 1 奖励 + 尾字节），
   截图 `artifacts/a5_after_restart_ch2_20261218.png`。
5. 恢复 `/tmp/pkq_a5_backup.db`（必须先删 `data/pkq.db-wal` / `-shm`，否则旧 WAL
   会把验收数据重放回来），校验 role 1 `highest_stage=6` / gold 3124789 /
   `dungeon_clear` 27 行；重启 + 冷启动后章节岛显示第5/6章 24/24、第7章 0/30、
   第8章尚未解放（`artifacts/a5_final_island_ch7_20261218.png`），随后 `--close`
   回到主城。

**测试改动**：

- `tools/vertical_slice.py::battle_progress` 返回 4 元组 `(rows, perfect, rewards,
  page_hint)` 并断言整帧无尾字节；新号断言三页起点
  `[(1,30001,1001,0),(2,10001,2001,0),(4,33001,3001,0)]` + hint 0；清 30001 后
  frontier 移到 30002；清完第1章后变 `[(1,30011,1002,0),...]` 并新增
  `cs_battle_info(1,1002)` 双节点断言；页 2/4 断言改为 frontier 领先副本 id
  `(2,10002,2001,1)` / `(4,33002,3001,1)`；所有调用点同步 4 元组。
- `tools/persistence_check.py` 导入 `CHAPTER_2_ID`/`DUNGEON_3`/
  `HARD_DUNGEON_1`/`ISLAND_DUNGEON_1`，新增重启后断言「chapter 2 frontier
  survived the restart」：`[(1,30011,1002,0),(2,10001,2001,0),(4,33001,3001,0)]`
  + hint 0。
- 基线复核：build / `--self-test` / ctest 全绿；`vertical_slice` **272 ×2**
  全 PASS；`persistence_check` **184** 全 PASS。


## 2026-12-18 A7 主城「冒险」原入口真机闭环（ARM64 清单第 7 项）

**结论**：主城底栏「冒险」原入口已恢复。根因是 fix28 为绕过早期 `spSkeleton_create(NULL)`
把 `PM_AbsolvedInterface::allowShow` 补成 `false`，导致
`PM_LayerCommand::initFunctions @0x13fe9f0` 的 `bindEntry2Target(303, +0x1d8)` 跳过
`PM_AbsolvedEntranceWnd`，留下 size 0 空节点。删除该补丁并重建 `libgame_fix28.so` 后，
主城真实出现「冒险」按钮，点击进入原 `PM_LayerAbsolvedIland` → 章节 → 原
`PM_LayerDungeonUnit` → 原 `PM_LayerDoungenDetail`，无 frida 注入面板。

**改动**：

- `tools/patch_client_loading.py`：删除 `PM_AbsolvedInterface::allowShow @0x118762c`
  的 `return false` 补丁（保留 `setRoleHeadFrame`、CAS、`--m6/--m6b/--m10`）；重建
  `build/libgame_fix28.so`，与手动恢复原字节的测试镜像 md5 一致
  `f127602273adbec7dfbd5a871069a338`。
- `tools/m5_launch.sh` 头注释同步；`tools/frida_open_chapter.py` 标注仅测试辅助，
  原入口已修复。

**真机路径与证据**：

1. `bash tools/m5_launch.sh` 冷启动（新 fix28 已在设备）：`M5 PASS (error get=0)`，
   `TK_SceneMain::init loading time 0.775608`。
2. 主城底栏 `PM_AbsolvedEntranceWnd tap=(540,2119)` 为真实按钮（截图
   `artifacts/a7_main_entry_20261218.png`）；点击 `(540,2119)` 打开原
   `PM_LayerAbsolvedIland`（第5章 24/24、第6章 24/24、第7章 0/30、第8章尚未解放；
   `artifacts/a7_chapter_island_20261218.png`）。
3. 点第7章节点 `(540,488)`：服务端 `0x27db in=3B -> out=80B`，原
   `PM_LayerDungeonUnit` 显示第7章 30 个副本节点（绿毛虫等，0/30；
   `artifacts/a7_chapter7_dungeons_20261218.png`）。
4. 点首个副本 `(268,1821)` 打开原 `PM_LayerDoungenDetail`（绿毛虫、推荐等级16、
   消耗体力1、每天剩余挑战次数30/30、挑战/扫荡/决斗；
   `artifacts/a7_dungeon_detail_20261218.png`），点关闭 `(988,770)` → 副本层返回
   `(1003,390)` 回章节岛 → 章节岛返回 `(116,325)` 回主城
   （`artifacts/a7_returned_main_20261218.png`）。全程无 SIGSEGV/SIGABRT；DB 未改动
   （role 1 `highest_stage=6`、27 条 3 星记录、gold 3124789）。
5. 基线复核（无服务端代码改动）：build / `--self-test` / ctest 全绿；
   `vertical_slice` **272 ×2** / `persistence_check` **184** 全 PASS。


## 2026-12-18 A8 图鉴面板原入口 + A9 宝典红点/推送真机闭环（ARM64 清单第 8、9 项）

**结论**：A8、A9 两项均完成真机验收，基线 **vs 274 ×2 / pc 185**，schema **v36**。

**A8 图鉴面板**：旧结论「窗口打不开」根因是 `PM_LayerCampaign::initSelectGer` 把 HUD
节点 `m_pNodeChat1` 藏起来做新手引导，只有 `PM_LayerCampaign::onResetWnd` 会恢复，
序章场景无人 dirty 层 → 图鉴按钮不在屏上。`tools/patch_client_loading.py` 新增/恢复三处：
① `0x13DC728`（`eventType4` 返回后）调 `onResetWnd`（HUD cave `CAVE+0xE0`）；
② `PM_LayerPokedex::create`（`0x1767FF0`）入口先 prime `PM_PokedexManager::getInstance()`
（`CAVE+0x80`），对齐正常 loading 序的回调注册顺序；③ `0x1766D04` 给 `onResetWnd`
循环的 tab 槽加 null 守卫（`CAVE+0xB0`）。另恢复 `0x1E4CDC0` 的 `pushLayer` 第三参为
`mov w2, #0`（旧补丁误当 addChild tag，导致登录层不挂）。`build/libgame_fix28.so`
md5 `91bfbc53519fe128f5caaf21659719cc`。

真机（无 frida 注入面板）：`bash tools/m5_launch.sh` → 点 `(540,1900)` 主城 HUD 真实
出现图鉴按钮 → 点 `(95,1182)` 打开原 `PM_LayerPokedex`：`0x2d59 in=0B -> out=30B`、
`gather manual role=1 boxes=1001(2/104,0) 2001(0/104,0) flags=4`、`0x2d54 in=1B -> out=147B`；
切 tab `(45,400)`/`(45,570)` 各发一条 `0x2d54`（tag1/tag2）。给 role 1 播 20 个 area5
`gerlight` 后 `light=2006(20/20,1)`，点领取 `(890,1838)` → `0x2d5b in=4B -> out=28B`、
推送 `0x2d57 out=15B`（及 `0x2975/0x277d/0x277f/0x27c3`），DB `pokedex_claim(1,2006,...)`、
role1 `gold=53124789 diamond=13982`，重启后仍是已领取。截图 `artifacts/a8_*_20261218.png`。

**A9 宝典**：schema v36 新增 `handbook_read(role_id, ger_id, rank)`（key `(ger_id<<16)|rank`）。
`0x5AA3` 每行 `red` = 拥有且未读；`cs_gerBook_ger` 0x5AAD `{u32 gerId, u16 rank}` → `0x5AAE`
写表并回 `u8 0 + u32 gerId + u16 rank + u16 n + n×u8` 剩余红点 tab；新精灵入包前后快照
owned base rows 与系别闪光等级，推 `0x5AAC` + 当前打开 tab 的 `0x5AA3`，等级上升推
`0x5AB5`（`OnMailDrawReward` 发精灵路径接入；`OnMailGrant` 加测试用 `u16 ger_id + u32 ger_count`
尾巴）。

真机：主城 `(241,1938)` 开原 `PM_LayerGerHandBookMain` → tab5 带红点 → 点开带红点格子
`0x5aad in=6B -> out=12B`、`handbook_read=(1,5020,0)`、红点消失；第二会话发 5040 邮件并
领取 → `gerbook unlock push rows=1` / `gerbook ability lvup push dept=2 level=2 count=3`，
向已开面板 session 推 `0x5aac out=15B` / `0x5aa3 out=36B` / `0x5ab5 out=10B`，面板 tab5
即时多出该行、闪光能力页炎系 `能力等级 2`；重启服务端 + 冷启动后 tab5 仍无红点、5040 仍在。
截图 `artifacts/a9_*_20261218.png`。

**断言**：`vertical_slice` 27 改为 red=1 并新增 27a（0x5AAD→0x5AAE 红点清零）与 27i
（0x5AAC/0x5AA3/0x5AB5 推送）；`persistence_check` 新增 0x5AAD 跨 SIGKILL 红点保持；
`SCHEMA_VERSION` 36。基线 build / `--self-test` / ctest / **vs 274 ×2** / **pc 185** 全绿。

## 2026-12-18 A10–A14 家园收尾（schema v37，协议/持久化）

**改动**：`homeland` 增 `unlocked/monster_uid/mating_times/mating_cool_until/mating_add`
（v36→v37 五条 ALTER，旧行默认 1/0）；`GetInfo` 按已解锁前缀下发六块地；A10 收获尾
发 `{u8 type=1,u32 coin}`（`coin=harvest*(100+add_energy)/100`）；A11 `0x4ef1→0x4ef2`
顺序解锁 + `0x4eec` toast 2..6 + 扣 `needDiamond`；A12 `0x4eef→0x4ef0` 朋友信息 /
`0x4f04→0x4f05` 朋友日志 + 离线 `LoadRoleById` + 朋友加能量 + actor 名字日志；
A13 catalog `ger_compose` 64 行（36 xml + 28 mega：7210..7280→7010..7080、
7801..7820→7501..7520，need 80），`0x4f0b→0x4f0c` 列表、`0x4f09→0x4f0a` 单 u8
status 0/1/2；A14 `0x4efa→0x4efb` 守护（非法 toast 10，成功广播 `0x4f07`）、
`0x4efc→0x4efd` 交配（target 冷却 3600s、+10%、广播 `0x4f06`、错误 7/8/9）。

**测试与基线**（临时 12384/12387，完成后已清理）：
- build / `./build/pkq-server --self-test`（`self-test: all checks passed`）/
  `ctest --test-dir build --output-on-failure`（1/1 Passed）。
- `python3 tools/vertical_slice.py 12384 <随机号>` ×2：末行 `ALL CHECKS PASSED`，
  PASS 行数 **286**（原 274 + 12）。
- `python3 tools/persistence_check.py --port 12387 --db /tmp/... --binary ./build/pkq-server`：
  `ALL CHECKS PASSED`，PASS 行数 **190**（原 185 + 5），含 phase 37 v36→v37 迁移/
  六块解锁跨 SIGKILL 与 phase 41b 守护/交配/合成跨 SIGKILL。
- 本轮**未执行 AVD 真机验收**（12381 旧 build 与 `data/pkq.db` 未动）；
  A10–A14 的原面板真机确认留待后续冷启动补截图。

## 2026-12-18 A10–A14 真机验收（进行中）+ 成熟归一化修复

**真机侦察与已通过项**：备份 `data/pkq.db` 到 `/tmp/pkq_before_a10.db`；sqlite3 预置
role1 `homeland.stage=1`、`homeland_build(1,2,level=1)`（种植园建筑亮）、种子 30005/肥料
4501/7210 和移除 7010；role2 置 `unlocked=1` + plot1 已种。冷启动 `bash tools/m5_launch.sh`
（`M5 PASS (error get=0)`），主城右移后点 `(493,1399)` 进入 `PM_LayerHomeLandMain`
「我的种植园」（截图 `artifacts/a11_home_scene_20261218.png`）。真机完成：
- **A11 解锁 plot2**：`tap 798 1605` → `PM_LayerUnLockMachineRemind` → 确定 `(362,1452)`：
  `[world] homestead unlock role=1 machine=2 level=40/200 diamond=2 left=13782`，
  `0x4ef1 in=1B -> out=24B`；DB `homeland.unlocked=2`、diamond 13982→13782；
  截图 `a11_unlock_click_20261218.png` / `a11_unlocked_plot2_20261218.png`。
- **A10 播种 plot1**：`tap 310 1601` → `PM_LayerHomeLandChooseSeed` → 选种 `tap 480 1350`：
  `homestead seeding role=1 machine=1 seed=30005 end=1797587380 harvest=10137`，
  `0x4ef7 in=3B -> out=24B`；DB plot1 end=1797587380、item 30005→4；
  截图 `a10_seed_click_20261218.png` / `a10_seeded_20261218.png`。
- **A14 守护设置**：`tap 540 1278` → `PM_LayerHomelandPetList` 选第一条：
  `homestead change_ger role=1 uid=126 accepted=1`，`0x4efa in=8B -> out=8B` +
  push `0x4f07 out=14B`；DB `homeland(1).monster_uid=126`；截图
  `a14_guardian_entry_20261218.png` / `a14_guardian_set_20261218.png`。

**真机暴露的服务端缺陷（已修）**：等 120s 后点 plot1 无 harvest 请求。objdump
`PM_HomeSteadMachine::isMature @0x13f9fac` 判据是 `endSecond == 0 && seed != 0 &&
harvest != 0`，`isGrowning` 是 `seed != 0 && serverTime < endSecond`。服务端原先把绝对
`end_sec` 一直下发，到期后既不生长也不成熟，`onMachineClicked` 只落 `onViewMachineInfo`，
永远不发 `cs_homestead_harvest`（Frida `/tmp/debug_click.py` 及 objdump 坐实；客户端构造里
已注册 `0x4ef9` handler）。修复：`world.hpp` 加 `kScHomesteadUpdateMachine=0x4EF9` 与
`SettleHomesteadRipe`；`world.cpp` 新增 `HomesteadMachineForWire` 对 `get_info`/朋友信息/
拒绝行统一归一化 `end_sec<=now → 0`，TickLoop 每 tick 扫描到期机器，DB `end_sec=0`、
`SaveRole`，通过 timed writer 推 `0x4ef9` 24B 行并打日志
`[world] homestead ripe role=…`。

**回归基线**：build OK / `--self-test` passed / ctest 1/1；`vertical_slice` 随机号 ×2
（各用干净 `/tmp/pkq-vs-new.db`）均 **286 PASS / `ALL CHECKS PASSED`**；
`persistence_check` 新增 phase 41a（2 条：past `end_sec` 重启后收 timed `0x4ef9` push
且 `end=0`/DB=0，`get_info` 可收并支付 harvest 奖励）后 **192 PASS /
`ALL CHECKS PASSED`**（`SCHEMA_VERSION=37`）。临时 12384/12387 已清理；12381 旧 build
与 `data/pkq.db` 保留真机验收态待补收获/A12/A13/A14。

## 2026-12-18 A10–A14 真机验收完成 + 0x5149/0x5152 朋友家园入口

**新增协议帧（朋友家园左右箭头）**：读 `PM_HomeLandManager::cs_home_get_friend @0x13f4e2c`
/ `sc_home_get_friend @0x13f5044` / `sc_home_cirrus_info @0x13f6d94` 与
`PM_HomeLandInterface::goFriendStead @0x13f1000`，服务端补：
- `0x5149 cs_home_get_friend {u32 roleID} → 0x514a`：`u8 stage(=homeland_stage) + u16 n +
  n×{u32 buildType(1..8), u32 level, u32 maxLevel} + u32 friendLevel`；离线角色走
  `ResolveHomeRole`；日志 `home get friend role=… target=… builds=… level=…`。
- `0x5152 cs_home_cirrus_info {u32 roleID} → 0x5153`：`u32 0 + u16 0`（暂无星云模型）。
- `frame.hpp` 加 `0x5149→0x514A`、`0x5152→0x5153`；`vertical_slice.py` 加 A12 前置检查
  （8 行建筑 level 0/max 20、friendLevel=1、cirrus 6B），PASS **286 → 287**。

**A10–A14 原面板真机（AVD，无 frida 注入）**：
- A10：种植园真实选种/播种 30005（`homestead seeding` end=now+120）；到期 tick
  `homestead ripe` 推 `0x4ef9` 后点地块发 `0x4ef5`→`0x4ef6`（日志 `harvest coin=10137
  badge=60 bonus=0% gold=53134926` / `53145063` / `53155200` / `53165337` / `53175474`），UI 节点
  `PM_HomeLandHarvestEffect` 含 `CCLabelTTF "10.13千"`（30005 金豆文案）；截图
  `a10_ripe_plot2_20261218.png`、`a10_ripe_plot1_20261218.png`、`a10_plot2_seeded_20261218.png`、`a10_home_after_restart_20261218.png`。
- A12：自家种植园右上箭头 `(1026,691)` → `0x5149`/`0x5152` → `0x4eef` 朋友家园
  「guest_3的种植园」；点朋友地块 `(310,1601)` 打开原 `PM_LayerMachineInformation`
  （进度 51.09%、基础产量 10.13千、守护 5%）；截图 `a12_friend_home_20261218.png`、
  `a12_friend_machine_20261218.png`。注：`updateButton` 藏加能量按钮 `+0x270`，面板上
  未点出朋友加能量（协议由 vs/pc 覆盖）。
- A13：主城背包 `(282,2119)` → `PM_LayerMixPackage` 道具 tab 选 7210 合成面板「合成」
  → `0x4f09 in=4B -> out=1B`、`compose cost=7210 x1 -> item 7010`（pre-push
  `0x297b`/`0x2975`），DB 7210 清零、7010=1；精灵碎片 tab 选 4501（40）「合成」→
  `compose cost=4501 x1 -> ger 5010`、pre-push `0x28ea out=88B`、DB 新增
  `ger(5010,star5)`；截图 `a13_compose_panel_20261218.png`、`a13_compose_mega_done_20261218.png`、
  `a13_select4501_20261218.png`、`a13_compose_ger_done_20261218.png`。
- A14：朋友家园 `PM_LayerMatingRemind` 确定 → `0x4efc in=4B -> out=12B` +
  `homestead mating role=1 target=2 guardian=5020 times=1 cool=1797594387 add=10`
  + `0x4f06 out=8B`，DB `homeland(1).mating_times=1`、`homeland(2).mating_cool_until=1797594387
  / mating_add=10`，朋友面板「冷却中」可见、「可进行基因融合」隐藏；截图
  `a14_mating_confirm_20261218.png`、`a14_mating_result_20261218.png`。

**最终基线**：build / `--self-test` / ctest 1/1；`vertical_slice` 用干净 db 跑两次各
**287 PASS / `ALL CHECKS PASSED`**；`persistence_check` **192 PASS / 0 FAIL**。临时端口
12384/12387 已清理；12381 服务端为当前 build，`data/pkq.db` 保留真机验收态（role1
unlocked=2、gold=53175474、badge=2220、homeland(1) mating_times=1、role2 guest_3
冷却/加成、四块空地块、30005=0）。A15 龙穴面板入口待做。


## 2026-12-18 A15 龙穴面板真实入口/渲染（schema 仍 v37，无客户端补丁）

**根因修正**：`PM_LayerDragonMain::init @0x158bf8c` 遍历 `PM_DragonManager+0xf0` map
时读取 node key = **targID**（+0x20），非 6 用 `(targID-1)` 索引 `this+0x348` 的 5 个
CCB 槽及 `this+0x370` 的 5 个进度条，key==6 走大 boss 分支。旧线缆把 nature 映射成
`targID = 100 + nature`（大 boss 6），`targID-1` 越界读对象才在 `init()+780` SIGSEGV；
此前归因「CCB 成员槽 null / 入口债」是误判。修复：`world.hpp` 改
`kDragonNormalIslandSlots=5`、`kDragonBigBossTargId=6`、`kDragonActiveIslandRows=6`；
`DragonTargIdForNature`/`DragonNatureForTargId` 只收发 1..6；`OnDragonWarBaseInfo`、
`OnDragonSelf` pre-push 均发 6 行（193B），`OnDragonSign` 槽只收 1..5；catalog 仍载入
`xml/item/dragonmine` 20 行模板（`natureType` 负责选模板/名称/图标），规则页原文
「5 个小首领 + 1 个隐藏大首领」。

**真机（AVD 1080×2340，无 frida 注入面板/回包）**：
- `frida_goto_plane.py --type 0x2c4` 进入 `PM_LayerUnionPlaneSign`（默认龙穴 tab），
  画面「当前难度：战力>0 / 剩余次数：3 / 进入战场(540,1958)」，截图
  `artifacts/a15_dragon_plane_entry.png`。
- 点 `进入战场`：服务端 `[world] dragon self role=1 islands=6 attack=0 damage=0`、
  `[net] cmd=0x3a23 in=0B -> out=68B`、`pre-push cmd=0x3a12 out=193B`；客户端同步
  `PM_LayerDragonMain::create()`，打开主面板，`logcat` 无 SIGSEGV。
- `frida_ui_text.py --nodes`：`PM_LayerDragonMain`、6 个 `PM_NodeSmallBossPoint`、
  `龙灵宝箱`、`伤害排名`、5 个普通首领名（疯狂的轰天龟甲兽 / 疯狂的幽晶黑炎龙 /
  疯狂的棘齿霸王 / 疯狂的超级皮神 / 狂暴的快龙）、各行 `100%`、`12077秒后激活首领`、
  以及 `造成的伤害 : +50%` / `受到的伤害 : -50%` 节点；截图
  `artifacts/a15_dragon_panel.png`。
- `frida_dragon_state.py`：`boxes=3 rows island=6 role=1 craft=0`、
  `canBattleTime=3 planeLevel=1 buyNeedGold=20000 buyLeft=3`、
  `isSign=1 isInWar=1 attack=0 damage=0`。
- 顶部 `伤害排名(988,434)` 打开原 `PM_LayerDragonDamage`（表头 名字/区服/等级/伤害，
  标题「队伍伤害排名」）；本服 0 架飞机，数据源 `PM_DragonManager+0xb0` 为空故空表，
  截图 `artifacts/a15_dragon_rank.png`。规则页 `artifacts/a15_dragon_rules.png`。
- 返回飞机页再次点 `进入战场`，第二遍 0x3a23 仍正常打开（`a15_dragon_panel_reopen.png`），
  全程无 SIGSEGV。
- DB 一致：`data/pkq.db` `dragon(role_id=1,day=20261218,plane_level=1,battles_used=0,
  bought=0,box_opened=0,sign=0,attack=0,damage=0)`、`dragon_island` 空 → 0x3a12
  6 行全 `100000/100000`，对应画面 5 行 `100%` 与满血条。

**断言与基线**：`tools/vertical_slice.py` 常数改 `DRAGON_ACTIVE_ISLAND_ROWS=6` /
`DRAGON_TEST_ISLAND=5`，28g/28h/28i/28j''/28k/28o 等期望改 6 槽与 slot 5；
`tools/persistence_check.py` phase 39 期望 1..6，phase 40 种 slot 5=99000 / slot 4=0
并打 slot 5；`tools/modules/dragon.json` 更新 hit5/active5/detail5 与 payload
（签 05、打/查 targID 00000005）。临时 12382/12387 各用新 db 验证：
build / `--self-test` / ctest 1/1 / `vertical_slice` **287 ×2** / `persistence_check`
**192**，全部 `ALL CHECKS PASSED`；schema 仍 **v37**。12381 已重启为当前 build，
`data/pkq.db` 未改；`build/libgame_fix28.so` 未动（md5 `91bfbc53519fe128f5caaf21659719cc`）。
下一步 A16 转生入口与 UI。


## 2026-12-18 A16 转生入口与 UI（A 区 16/16 清零；无代码/schema 改动）

**准备**：停 12381，备份 `data/pkq.db` 到 `/tmp/pkq_a16_before.db`，把 role 1 的
`role_rank` 从 1 改回 0（`level=50`、`dungeon_clear=27`、`dojang_clear=10` 已在库），
重启 12381 并 `bash tools/m5_launch.sh`（`M5 PASS (error get=0)`）。

**入口与 0x27B7→0x27B8（原按钮）**：
- 主城 `队伍(94,2119)` → `PM_LayerFormationMain`，点左上训练师头像
  `PM_NodeFormationRoleIcon(81,272)`：`onIconClick` 选 index 0，`this+0x1d8=1`，
  `RefreshCurrentLayer` 建 `PM_LayerFormationTrainerEquip`（截图
  `artifacts/a16_trainer_equip.png`，画面底部有「转生」图标）。
- 点 `转生` 图标 `(287,1167)` → `PM_LayerFormationTrainerEquip::onRevive` 调
  `TK_RoleData::cs_role_can_transmigration`：日志
  `[world] role can_transmigration role=1 rank=0 level=50/50 normal=27/1 ... can=1` +
  `[net] cmd=0x27b7 in=0B -> out=28B`。`onServerMsgRecv` 收 `0x27b8` 调
  `PM_LayerMainTrainerRank::create()`（`artifacts/a16_trainer_rank_panel.png`）：
  标题「训练师转生」；三行 `角色等级达到50级 (50/50)`、`拥有0个3转精灵 (0/0)`、
  `通关普通副本第100章 (27/1)` 均打绿勾；底部「转生」按钮可点（`+0x208 = canRank = 1`）。
- 注：冷启动登录后 `PM_LayerFormationMain::init` 也会因 `rank=0 && needLevel==0` 自动发
  一次 0x27b7（日志首条 28B），打开训练师页时又手动发一次。

**0x27B5→0x27B6 与落库**：点面板「转生」(540,1737) →
`[world] role do_transmigration role=1 rank 0 -> 1`、
`[net] cmd=0x27b5 in=0B -> out=4B`；随后客户端自动发
`[net] cmd=0x27d9 in=0B -> out=124B`（`cs_battle_progress`，只在
`sc_role_do_transmigration` 读到 status=1 且 rank=1 时发，证明 0x27b6 成功分支），
并回到主城；DB `select role_rank ... = 1`。

**道馆 11 开启**：主城 `试炼(798,2119)` → `PM_LayerProvingMain` 点 `道馆` 卡 `(540,750)`
→ `PM_LayerDojangMain`（`cmd=0x27f5 in=0B -> out=46B`）。上滑到 9–12 章：
第 9「湛蓝道馆」/第 10「满金道馆」为「扫荡」，第 11「烟墨道馆」为蓝色「挑战」，
第 12「绿岭道馆」灰锁 + `通关转生后普通副本第30章解锁`，13–16 同理锁（截图
`artifacts/a16_dojang_ch11.png`）。未点挑战，避免产生额外通关状态。

**重启保持**：`pkill 12381` 重启服务（`role.role_rank=1`）→ 再次 `m5_launch.sh`
`M5 PASS (error get=0)`；重启后日志无 0x27b7（rank!=0 不再是待转生态），
`frida` 读 `TK_RoleData+0x1a4 = 1`；主城→试炼→道馆 (`0x27f5 -> out=46B`) 上滑，
烟墨道馆仍「挑战」、绿岭仍锁（`artifacts/a16_dojang_ch11_after_restart.png`）。
全程 `logcat` 无 SIGSEGV。`data/pkq.db` 当前为验收后状态（rank=1），备份
`/tmp/pkq_a16_before.db`（rank=0）。

**基线**：无代码改动；复跑 build / `--self-test` / ctest 1/1 / `vertical_slice`
**287 ×2** / `persistence_check` **192** 全部 `ALL CHECKS PASSED`。A 区 16/16 完成，
下一步 B1。

---

## 2026-12-18 B1 扭蛋剩余三条（切片 2：开箱 + 奖池刷新时间）

服务端新增 `cs_box_item 0x2EE1 → sc_box_item 0x2EE2`（单开）、
`cs_box_item_multi 0x2EED → sc_box_item_multi 0x2EEE`（一键开 `count` 1..100）、
`cs_box_shopboxdtl 0x2EF4 → sc_box_shopboxdtl 0x2EF5`（登录自动发，9×u32 日刷新）：

- 开箱回包：`u8 status, u16 n, n×{u8 wire_type, u32 value}, u16 itemId`；status=1 成功，
  status=2 拒绝只回 1 字节（非礼盒/未知 id/count=0/超限/库存不足）。`wire_type` 1=金币
  （value 直接数值，底层 20007）、6=装备道具 `(id<<16)|count`、7=精灵 `(type<<16)|count`。
- 奖池：`xml/item` Type 24 459 行无概率列，服务端按 id 家族自建确定性模型：21510→金币×1000；
  11..17→同星 Type 50..55；21..26→同星非闪光精灵；70..76→同星 Type 94/95；134..137→Type 95；
  158..161→Type 94；其余 `100*star` 金币。多开 `AppendBoxReward` 合并同类行（≥6 cap 0xFFFF），
  `ApplyBoxRewards` 按精灵行 `count` 生成多只；RNG seed 含 role.id/today/item_id/开箱前库存。
- 推送/落库：`SaveRole` 后回包；pre-push 奖励道具、`0x28ea` 新精灵、货币（新增金币时）；
  礼盒消耗不推 `0x297b/0x2976`（客户端用尾部 itemId 自删）。
- 协议与持久化断言：`tools/vertical_slice.py` 第 32 节 +6 条（`0x2EF5` 9 时间戳、拒绝用例、
  金币箱单开 +1000 与库存 6→5 无礼盒删除推送、5 箱多开聚合 5000、1 星装备箱两件 Type 50..55、
  7 星精灵蛋两只非闪光 7 星精灵 + `sc_ger_new_list`），`tools/persistence_check.py` phase 48
  （金币/装备/精灵三池 + SIGKILL 后礼盒清零且奖励保持）。
- 真机（arm64 AVD 原面板/原按钮，无 SIGSEGV）：登录日志 `cmd=0x2ef4 in=0B -> out=36B`，
  `tools/frida_shopdtl_state.py` 读出 `PM_CallShopInterface` 3 卡×3 档刷新时间均为 `1797609600`；
  背包 `(282,2119)` 礼盒页单开 84×1：`box open ... box=84 count=1 left=1 rows=1 coin=53175974`、
  `0x2ee1 in=2B -> out=10B`、pre-push `0x277d/0x277f/0x27c3`、金币 +500；一键开 81×2：
  `box=81 count=2 left=0 rows=1 coin=53176974`、`0x2eed in=6B -> out=10B`、金币 +1000；
  主城 `(428,970)` 原扭蛋面板回归正常（登录已发 `0x2ee7 out=59B`、`0x2eef out=8B`）。
  截图 `artifacts/b1_bag_box_20261218.png`、`b1_box_single_popup_20261218.png`、
  `b1_box_multi_popup_20261218.png`、`b1_egg_panel_20261218.png`。
- DB 终态：`role.gold 53175474 -> 53176974`、`item 84` 2→1、`81` 2→0、`63` 2，备份
  `/tmp/pkq_b1_before.db`；schema 仍 v37。基线复跑：build / `--self-test` / ctest 1/1 /
  `vertical_slice` **293 ×2** / `persistence_check` **194** 全 `ALL CHECKS PASSED`。
  下一步 B2 活动中心/日常（`0x4971/0x5A45/0x2E7D/0x2EA9/0x2649`）。


---

## 2026-12-19 B2 活动中心 / 日常系统（schema v38；真机招财 + 领体力闭环）

### 服务端

- **0x2E7D → 0x2E7E**：`u16 n + n×{u32 activityID, string frame, string name,
  u16 activityType, u8 opeNum, u8 isSpecial}`。`activityID` 用 `xml/activatys` 的
  `type`（与 FunctionManager 的 `0x1F5..0x208` 相同）：固定顺序 `0x1F6 招财 / 0x1F5
  体力泉水 / 0x202 体力益处 / 0x1FE 月卡 / 0x1FA tvcard / 0x1FC 鞭炮 / 0x1F9 等级赛 /
  0x1FD 抢购 / 0x1FF VIP商店 / 0x208 成长基金`，frame=`btn_event_001..010.png`，
  `activityType=1`，`opeNum=0`。
  - **真机发现的关键点**：`TK_MoneyEevntManager::getShowArray` 先按固定表为十个
    内置函数建 `isConfig=0` 的入口，再把 0x2E7E 行建为 `isConfig=1` 的 config 入口；
    若行 `isSpecial=0`，`PM_ActivatyMainLayer::initFunctions` 会把第一行 config 节点
    当成初始选中，导致画面空白（generic `TK_LayerEventDetail`），点招财发
    `cs_activity_info(502)` 也没有 unit 可画。把行 `isSpecial=1` 后，行仍留在
    eventList 供 `getOpeNum` 读，但不再建 config 节点；初始选中回到内置 0x1F6，
    直接显示 `TK_LayerEventChangeCoin` 招财页（无 0x2E86）。
- **其余小帧**：`0x2E86→0x2E87` 回显 id + 完整零值长帧（`u8 type, string, u16 0,
  u32 0, u32 0, u16 0, u8 0, u8 0`）；`0x2EA9→0x2EAA` 五字段全零；`0x4971→0x4972`
  `u32 0, u16 0`；`0x5A45→0x5A46` 回显 1B，仅 param 2 追加 `u32 LocalDayStart,
  u32 +7d, u16 1`；`0x2649→0x264A` 5×u32 0。
- **tvcard**：`0x3AFD→0x3AFE` 4 张 `isTurnOver=0` + 金币 1000/2000/3000/5000 奖励、
  1 行 50 钻消耗、`endTime=now+7d`、`activityID=0x1FA`；`0x3B00→0x3B01` 成功
  `u8 1 + u16 4` + 4 卡 + 选中卡并立即发金币 + `0x277D`，坏下标 `u8 2 + u16 0`。
- **招财 / 日常**：`0x2790→0x2791` `30000 / 10`；`0x279A→0x279C`（`frame.hpp`
  `ResponseCommandFor` 映射）：`type=5` 按 vip0 `coinbuymax=2` 限次、`coinbug`
  阶梯（前两次各 1 钻）扣钻加金币、写 `coin_buy_times`、推 `0x277D/0x277F/0x27C3/
  0x4E8C` + 任务 2012（`coin_buy_times` 第 1/2 次后 daily 2012 行 `(2,1)/(2,2)`，
  成就 20068–20076 封顶 `(2,min(2,value))`）；第 3 次回 `status=3`（客户端在
  `0/2` 时自己弹 VIP 上限框，不发请求）。`type=1` 走体力多买（+120 体力/次，
  `energy_buy_times+1`，推 0x2782 + 0x4E8C）。
- **活动中心领体力**：`0x2EA7→0x2EA8` 4 槽 `[LocalDayStart, LocalDayEnd)`、
  `energy=60`、`isGet=2` 表示已领；`0x278E→0x278F` `{u8 status}`，1 成功 / 3 已领 /
  4 越界（另留 2=满）。`role_daily` key 14 招财次数、15 领体力次数、16 槽位位图；
  条件 130 读 key 15（4 条日常 40025/40039/40057/40077 可领，40025 发 15 活跃度 +
  3000 徽章 + 0x4E8C）。**顺手修 bug**：`Role::AddDailyCounter` 是加法 delta，
  领体力位图必须只加单个 bit（原写法 `AddDailyCounter(mask|bit)` 在第二次领取时会
  把 1 累成 4、再累成 9；persistence 阶段 49 抓到，改后 mask=1→3）。
- **schema v38**：`role.coin_buy_times INTEGER NOT NULL DEFAULT 0`（v37→v38
  `ALTER TABLE`，role SELECT 尾列、SaveRole `?18`），快照字段 31
  `setCoinBuyTimes`；`tools/persistence_check.py` `SCHEMA_VERSION=38`。

### 断言与基线

- `tools/vertical_slice.py` B2 断言（活动列表/小帧/招财两买 + 第三次拒/体力多买/
  领体力四槽/任务 2012 + 130 领取/tvcard info+select+坏下标），总数 **299 ×2**
  （两个 fresh db，`ALL CHECKS PASSED`）。
- `tools/persistence_check.py` 新增 phase 49：SIGKILL 前招财 1 次 + 领 slot1，
  重启后 `role.coin_buy_times=1`（快照 31 一致）、金币/体力、槽位 isGet=2、再领 slot2
  成功、再领 slot1 返回 3、`role_daily` key 14/15/16=(1,2,3)；另测 v37→v38 迁移
  （旧库 role 行保留、新列默认 0、user_version=38）。总数 **197**，
  `ALL CHECKS PASSED`。build / `--self-test` / ctest 1/1 全绿。

### 真机（arm64 AVD，1080×2340，无 frida 注入面板/伪造回包）

- 准备：停旧 12381，备份 `data/pkq.db` → `/tmp/pkq_b2_before.db`（schema v37），
  用新 build 重启 12381（日志 `/tmp/pkq_b2_device.log`），`bash tools/m5_launch.sh`
  → `M5 PASS (error get=0)`；登录期 `0x2e7d in=0B -> out=397B`、`0x2ea7 out=42B`、
  `0x2790 out=6B`、`0x2649 out=20B`、`0x4971 out=6B`、`0x2ea9 out=6B`、
  `0x5a45 in=1B -> out=11B` 全部正常。
- 主城点 `活动 (418,466)` 打开 `PM_ActivatyMainLayer`（顶部「日常活动 / 充值礼包」，
  横向滚动 10 个内置入口，默认选 0x1F6 招财）；服务端日志只有 `cmd=0x2e7d -> 397B`
  和 `cmd=0x3afd -> 136B`，**没有** 0x2e86（config 行被 `isSpecial=1` 屏蔽，
  内置招财页直接由 `PM_ChangeCoinInterface::createFunctionDialog` 建出）。
- 招财：截图 `artifacts/b2_activity_zhaocai_20261219.png` 显示「剩余招财次数: 2/2 /
  消耗: 1 / 获得: 30000」与「招财一次/招财十次」；点猫金币 `(530,2040)` →
  `[world] coin multi buy role=1 count=1 cost=1 times=1 gold=53206974`、
  `cmd=0x279a in=3B -> out=14B`、pre-push `0x277d/0x277f/0x27c3/0x4e8c out=77B`，
  飘字「招财成功，获得了金币30000。」，次数 1/2（`b2_zhaocai_buy1_20261219.png`）；
  再点一次 `times=2 gold=53236974`，次数 0/2；第三次客户端本地弹「招财次数达到上限 /
  招财次数已达上限，充值成为更高的vip，可增加购买次数」，服务端无新 0x279a
  （`b2_zhaocai_limit_20261219.png`），`(1023,870)` 关闭。
- 活动中心领体力：点顶部第二个入口 `(306,394)` 进入 `TK_LayerEventRecoveryEnergy`
  （「休息中」+ 火恐龙 + 四盘菜，`b2_energy_panel_20261219.png`）；点鱼盘
  `(130,1520)` → `[world] role get energy role=1 slot=1 energy=180 mask=1`、
  `cmd=0x278e in=1B -> out=1B`、pre-push `0x2782 out=6B` + `0x4e8c out=41B`，
  鱼盘当场变鱼骨（`b2_energy_claimed_20261219.png`）。
- 冷启动持久化：`m5_launch.sh`（新 session 2，`M5 PASS`）后主城顶栏
  `53.17百万→53.23百万`、`120/120→180/120`（金币/体力均来自 DB），
  `b2_after_restart_main_20261219.png`；重新进活动招财页仍 `0/2` + 红字提示
  （`b2_zhaocai_after_restart_20261219.png`），`(306,394)` 进体力页鱼骨仍在
  （`b2_energy_after_restart_20261219.png`）；全程无 SIGSEGV。
- DB 终态：role 1 `coin_buy_times=2`、`gold=53236974`、`diamond=13780`、
  `energy=180`；`role_daily(20261219)` key 2=2、14=2、15=1、16=1；schema v38。
  坐标写入 `tools/coords.json`（main_city.activity / activity_panel /
  recovery_energy_panel）。
- 备注：领体力按买体力/好友体力同口径允许溢出 120 挂机上限（客户端顶栏显示
  `180/120`，无裁剪）；`status=2`（体力已满）仍保留给需要拒绝的调用方。

## 2026-12-19 B3 其余高命中桩（schema v39；真机六条实收 + 头像框/培育室原面板）

### 协议与实现

- **`0x2D51 cs_gather_get_list → 0x2D52`**：请求 `u8 kind`；回包不是旧通用
  `5×(u16,u32)`，而是 `{u8 kind, u16 count, count × u32}`。kind 1 = 已拥有精灵去重
  `shape*10000000 + gerId`；kind 2/3 = 已拥有且 `catalog.FindItem` 可查的道具 id；
  kind 4 = 空；kind 5 = `xml/role_head_frame` id 1..117。`TK_DataShowPic` 把每个 kind
  装进不同数组（`+0x38` 是精灵/道具，`+0x60` 是头像框）。
  **真机 SIGSEGV 根因**：第一版直接把 `GerProto.star` 当 shape 发出，`PM_AbsolvedEntranceWnd::init`
  的 `spSkeleton_create` 崩在 `fault addr 0x38`；反编译
  `PM_MMOCampaignManager::getGerAnimationByGerIDByShape` 只处理 shape 1..3，>3 落
  默认 `"22000060"` 文本 id、缺入口 spine 路径。修法：`shape = clamp(star, 1, 3)`
  （`vertical_slice` 断言同样只要求 1..3 且 shape ≤ 精灵星级或夹到 3）。
- **`0x608E cs_pkqBook_bit_flag → 0x608F`** + **`0x6090 cs_pkqBook_set_bit_flag → 0x6091`**：
  客户端真实解析器是 `PM_CommonDataManager::sc_pkqBook_set_bit_flag`（`{u64 key,u8 value}`
  → `setFlag`）；`sc_pkqBook_bit_flag` 本身是空 `ret`。查询回 `{u64 key,u8 stored}` 默认 0；
  设置写 map、标 dirty、立即 `SaveRole` 并回显。落 schema v39 `role_flag` kind 1。
- **`0x4015 cs_maintask_bit_flag → 0x4016`** + **`0x4017 cs_maintask_set_bit_flag → 0x4018`**：
  同形 `{u64 key,u8}`，`TK_TutorialManager` 用功能位图（开局 `TK_SceneLoading` 自动问
  key 1/4；value 0 会 `getFuncTutorialDataByFunctionPartID` 重置到 firstStepID）。落
  `role_flag` kind 2。
- **`0x348B cs_race2_knockout_fighter → 0x348C`**：请求 `u32`（stage/area 选择，当前四区
  都出）；回 `u16 20` 行 = 4 area × 5。每行按 `arena_fighter::read` 写 2 个 combatant
  （`u32 role_id, string name, u8 is_male, u8 0, u32 head, u64 0, u64 power, u8 0,
  u32 level, u32 0, u16 0, u32 0`），随后 `u32 timestamp, u8 scoreA, u8 scoreB, u32 rec_id,
  u32 0, u32 fight_type, u8 diceA=6, u8 diceB=6`。side 0 = 本人（真实 id/name/level），
  其余 `KingRival<id>`、power = 自己战力 + 占位；`fight_type = 30 + area`，匹配
  `PM_LayerKingRaceGroup` 的 `fight_type % 10 == area` 过滤。
- **`0x38A8 cs_trumpet_recent_list → 0x38AD`**（**不是 +1**，+1 0x38A9 是别的命令；
  `ResponseCommandFor` 加 `case 0x38A8: return 0x38AD;`）：请求 `u8 kind`；回
  `{u8 kind, u16 0}`（本服无喇叭历史表）。
- **`0x41A3 cs_trainerRear_info → 0x41A4`**：请求 `u8 which`（非 0 = 产蛋/Product，0 =
  孵蛋/Brood）；回 `{u8 1, u8 which(products?1:2), u16 count, rows}`。产蛋行
  `u8 index 1, u8 type 1, u16 2, (u32 ger_id, u8 star)×2` + `u32 expire=now+600, u32 rest=600`，
  取 `role->gers[0..1]`；孵蛋列表空（数组由 `clearWhich` 清）。
- **`tools/vertical_slice.py`**：新增 gather 五 kind、pkqBook/main task flag get/set/get、
  race2 20 行（含真实 uid/name、`fight_type` 集合 {31,32,33,34}）、喇叭 kind 1/2 空表、
  trainerRear 产蛋行 + 空孵蛋断言，总计 **300 ×2**（两个 fresh DB，`ALL CHECKS PASSED`）。
- **schema v39**：`role_flag(role_id, kind, flag_key, flag_value, PRIMARY KEY(role_id,kind,flag_key))`；
  v38→v39 `CREATE TABLE IF NOT EXISTS`；`LoadRoleFlags` 在 `LoadHandbookReads` 之后，
  `SaveRoleFlags` 并入 `SaveRole` 事务并清 dirty。`tools/persistence_check.py`
  `SCHEMA_VERSION=39`，phase 50：SIGKILL 前后 `(2,0)/(7,0)` 查询→set→查询 1、未知 key 0，
  库 `role_flag` 精确 `[(1,2,1),(2,7,1)]`；另用删掉 `role_flag` 且 `user_version=38` 的
  副本重启，迁移到 39 后表存在且位图回 0；总计 **200**，`ALL CHECKS PASSED`。

### 真机（arm64 AVD，1080×2340，无 Frida 伪造回包/删节点）

- 备份 `data/pkq.db` → `/tmp/pkq_b3_before.db`；重启 12381（pid 2652，日志
  `/tmp/pkq_srv.log`，`[db] schema at version 39 (was 38)`）；`bash tools/m5_launch.sh`
  冷启动 `M5 PASS (error get=0)`。
- 服务端日志六条实收（session 1）：
  - `0x2d51 in=1B` ×5：`out=291/139/139/3/471B`（kind 1..5 全覆盖）；
  - `0x608e in=8B` ×5：`out=9B`；
  - `0x348b in=4B` ×4：`out=2622B`；
  - `0x38a8 in=1B` ×2：`out=3B`；
  - `0x4015 in=8B` ×2：`out=9B`；
  - `0x41a3 in=1B` ×2：`out=26B`。
- 原面板验证：
  - 主城头像 `(100,300)` → `PM_LayerRoleInfoHeader` 个人信息；`更换头像 (176,1457)` →
    `PM_ChangeHead` 头像设置（`artifacts/b3_change_head_20261219.png`）；点
    `头像框 (316,878)` → 客户端用 `0x2d51 kind 5` 的 117 帧 id 画出头像框列表
    （`artifacts/b3_head_frames_20261219.png`）；返回主城正常。
  - 主城 `培育室 (631,1938)` → `PM_LayerBroodMain` 培育室，产蛋栏显示双亲精灵 +
    10 分钟倒计时（`artifacts/b3_brood_20261219.png`）。
- 入口不可达证据（按用户要求不伪造回包/面板、不删节点）：
  - `PM_NodePkqBookEntrance` 在 `PM_LayerHome` UI 树为 `[hidden]`；
    `PM_PkqBookManager::getOpenState` 关闭态（`Proto_pkqBook` 未有 0x6082 回包），
    `PM_NodePkqBookEntrance::onServerMsgRecv` 只在 `0x6082` 且 getOpenState==0 时
    `PM_LayerPkqBookMain::create`；当前活动 0x19 入口不显示。
  - `PM_LayerKingRaceGroup` / `PM_LayerKingRaceInterface`：`createEntryDialog` 返回 0；
    真机 `赛场 (1000,2119)` 内只有竞技场/3V3/华丽大赛/异星战场/排位赛(锁)/海洋的珍宝
    六项，无 KingRace 入口；`TK_LayerEventEmperor` 等入口当前也不在可操作活动列表。
  - `TK_LayerHornBtn` 不在主城/聊天运行场景树；`TK_LayerHornMain::create` 调用方只有
    `TK_LayerHornBtn::onChatClick/Click2` 与道具使用，聊天面板底部仅频道/表情/发送三键。
  - `0x4015 cs_maintask_bit_flag` 消费方 `TK_TutorialManager` 无独立面板，仅开局加载
    自动请求（真机日志 ×2）。
- `adb logcat` 全量检查无 `Fatal signal`/`SIGSEGV`。
- DB 终态（只读验收）：schema **v39**；role 1 `role_rank=1, pvp_rank=1996,
  gold=53236974, diamond=13780, energy=180, coin_buy_times=2`；`role_flag` **0 行**；
  `role_daily(20261219)` key 2=2 / 14=2 / 15=1 / 16=1（B2 状态保持，无本轮新增改动）。
- 截图：`artifacts/b3_change_head_20261219.png`、`b3_head_frames_20261219.png`、
  `b3_brood_20261219.png`；新增实测坐标写入 `tools/coords.json`（`main_city.brood/role_info`、
  `role_info_panel.change_head`、`change_head_panel.avatar_frames_tab`）。

---

## 2026-12-19 B4 飞机技能/升级（schema v40；原面板升级 + 技能冷却真机验收）

### 协议与客户端解析

- `0x39d3 cs_carlos_plane_uplevel → 0x39d4`：请求为空；`sc_carlos_plane_uplevel @0x140b460`
  读 `ReadUINT8`，非 0 走拒绝/提示分支，0 走成功分支并 `setPlaneLevel(getNextID())`。
  所以成功必须回 **0** / 无下一级 1 / 材料不足 2；升级条件 = 当前
  `xml/item/megaaircraft` 模板的 `<updateneed>`（`20007` 金币 = `role->gold`、`20008`
  钻石 = `role->diamond`、其它 typeid 查背包 `FindItem`），扣完后 `plane_level = nextid`。
  `Id1` = 5,000,000 金币 + 1,000 钻石 → `Id2`（speed 60→78）。
- `0x3a08 cs_carlos_use_plane_skill → 0x3a09`：`cs_carlos_use_plane_skill @0x1409894`
  发 `u8 pos, u32 arg1, u32 arg2`；`sc_carlos_use_plane_skill @0x140998c` 读 `u8 status`，
  status 0 才继续读 `u8 pos + u32 useTime`；拒绝（未知 2 / 被动 3 / 冷却 4 / 未报名 1）
  只发 1B。返回 0 时 `PM_NodePlaneSkillButton` 开始 `tickTime` 倒计时并把
  `skill_use_time[pos]` 设为 `now+cd`（客户端本地进度圈 + 倒计时）。
- `PM_NodePlaneSkillButton`（`+0x1cc` slot、`+0x1d0` manager type=1 卡洛斯、`+0x1d8`
  `PM_Carlos_BaseSkill*`、`+0x1e0` template、`+0x1e8` 进度圈）在 `PM_LayerKarosMain` 建 4 个；
  `onResetWnd` 用 `PM_KarosManager+0x178` 技能 map 查 slot（map 由 `sc_carlos_self` 重建），
  `ccTouchEnded` 最终调 `cs_carlos_use_plane_skill(pos, targetServerID, targetRoleID)`；
  `itemForTouch` 用 `this+0x208` 图标 rect 判命中。
- 技能来源：`xml/item/item` 的 Type 105 道具 `23101..23415` 共 60 个（`月石隐形仪.Lv1` …
  `空间牢笼.Lv4`，Stack 1；客户端无 Type 105 handler，所有权由服务端背包推导）。
  按 `level=(id/100)%10`、`family=id%100`（1..15）同族取最高级、按 family 升序、最多 4 槽，
  `skill_id = level*1000 + family`；`xml/airplane_skill/airplane_skill` 60 行给
  `skill_cd`/`passive`（如 `1001` cd240、`1002` cd240、`1006` passive/cd0）。
  `0x39e5` 技能行 `u8 pos, u16 skill_id, u32 use_time, u16 cd` = 9B/行，与
  `PM_Carlos_BaseSkill::update` 读序一致。
- `plane_level` 联动：`OnKarosInfo.plane` 读 `state.plane_level`；
  `WriteCarlosPlayerPart` 的 `fly` 写 `craft->id`、`speed` 写 `KarosAircraftSpeed(...) * 10`
  （真机 `0x39e5` 实测 `fly=2 speed=78`），`OnKarosMove` 用当前 speed 算 `KarosTravelSeconds`。
  修正 `fly=0` 会让 `PM_NodeKarosAirCraft::setTemplete` 解空指针。

### 服务端改动

- `catalog.hpp/.cpp`：`AirplaneSkillProto` / `MegaAircraftCostProto` / `MegaAircraftProto` +
  `airplane_skills()` / `FindAirplaneSkill(uint16_t)` / `mega_aircraft()` /
  `FindMegaAircraft(uint16_t)`；`ParseXmlRows(text,"skill")` 解析技能表；
  `megaaircraft` 按 `<aircraft` … `</aircraft>` 切块后解析 `aircraft` 与嵌套 `item`；
  启动日志 `[catalog] 60 飞机 skills, 55 飞机 templates`。
- `domain.hpp`：`Role::KarosState` 增 `uint16_t plane_level = 1;`。
- `repository.cpp`：`kSchemaVersion = 40`；v39→v40 用 `PRAGMA table_info(karos)` 幂等检查后
  `ALTER TABLE karos ADD COLUMN plane_level INTEGER NOT NULL DEFAULT 1`；`LoadKaros` 读回
  并归一化 ≤0→1；`SaveKaros` 写 `?10`。
- `world.hpp`：新增 `0x39D3/0x39D4`、`0x3A08/0x3A09`、升级状态码 0/1/2、技能状态码 0/1/2/3/4、
  `kKarosMaxSkillSlots=4`、Type105 id 范围、`KarosPlaneState::skill_use_time[5]`、
  `OnKarosPlaneUplevel` / `OnKarosUsePlaneSkill` 声明。
- `world.cpp`：`KarosAircraftSpeed`、`KarosTravelSeconds(..., speed)`、`KarosSkillRow` /
  `KarosSkillRows`、`WriteCarlosPlayerPart` 写真实模板 id/speed、`OnKarosInfo` 写
  `plane_level`、`OnKarosSelf` 写实际 count + 技能行、`OnKarosPlaneUplevel`（查模板、扣
  `updateneed`、改 `plane_level`、`karos_dirty`、`SaveRole`、`PushCurrency`、回 `u8 status`）、
  `OnKarosUsePlaneSkill`（读 `u8 pos, u32 arg1, u32 arg2`、检查 sign/slot/passive/cd、
  写 `skill_use_time[pos] = now + cd`、成功回 `u8 0 + u8 pos + u32 useTime`）和 dispatch 两个 case。
  冷却存会话状态（重连清零），是单机服的明确取舍。

### 断言与基线

- `vertical_slice` B4 三组（技能成功+冷却/被动/无效、升级扣 5M+1000 与 `0x39d7`/`0x39e5`/`0x39e0` 的 plane/fly/speed
  切换、贫穷账号拒绝 status=2），总计 **303 ×2**（两个 fresh DB，`ALL CHECKS PASSED`）。
- `persistence_check` `SCHEMA_VERSION=40`，phase 51 断言升级扣费 / `plane_level=2` /
  技能行 1001 / 背包 23101 在 SIGKILL 重启后保持，旧库 v38→v40 迁移创建 `role_flag` 与
  `plane_level` 且旧行默认 1；总计 **202**，`ALL CHECKS PASSED`。
- build / `--self-test` / ctest 1/1 全绿（仅既有 unused 警告）。

### 真机（arm64 AVD，1080×2340，冷启动 `M5 PASS (error get=0)`，无 SIGSEGV）

- 备份 `data/pkq.db` → `/tmp/pkq_b4_before.db`；重启 12381（pid 53887，日志
  `/tmp/pkq_srv.log`，`[db] schema at version 40 (was 39)`）；手动插入 Type105 道具
  23101/23102/23106 各 1 供验收；`bash tools/m5_launch.sh` → `M5 PASS (error get=0)`。
- 升级：`~/pkq-venv/bin/python -u tools/frida_goto_plane.py --wait 5` 开原
  `PM_LayerUnionPlaneSign`，点飞机/仓库进升级面板；点 `升级 (540,1915)`（`frida_ui_text`
  的 label 坐标需按截图 -25px y 校正）→
  `[world] karos plane uplevel role=1 status=0 plane=2 next=2 gold=48236974 diamond=12780`、
  `[net] session 1 cmd=0x39d3 in=0B -> out=1B`，面板 滑翔机→直升机；截图
  `artifacts/b4_plane_upgrade_before_20261219.png`、`b4_plane_upgraded_20261219.png`；
  DB `plane_level=2`、gold −5,000,000、diamond −1,000。
- 技能：`frida_karos_send.py --cmd 0x39df` → `inWar=1`，`--cmd 0x39e4` 收 `0x39e5 out=89B`
  （`plane=2 skills=3`：1001/1002/1006），`PM_LayerKarosMain` 右侧画出三个技能按钮
  （`等级:1`）。真实按钮中心约 `(999,1450/1590/1730)`（节点树 label x/y 偏约 -70/-80）；
  首槽 `1001` 走客户端特殊分支不发包，第三槽 `1006` 被动不发包；点第二槽 `(999,1560)` →
  `ccTouchBegan`/`itemForTouch`/`ccTouchEnded` → `cs_carlos_use_plane_skill` → 服务端
  `[world] karos use plane skill role=1 pos=2 args=0/0 status=0 useTime=1797662677`、
  `[net] session 1 cmd=0x3a08 in=9B -> out=6B`；客户端第二按钮灰化并显示 240s 倒计时
  （实测 236+进度圈），截图 `artifacts/b4_skill_used_20261219.png`。临时 Frida probe 只
  hook `ccTouchBegan`/`itemForTouch`/`ccTouchEnded`/`cs_carlos_use_plane_skill` 观测调用链，
  **未伪造回包/删节点**。
- DB 终态：schema **v40**；role 1 `gold=48236974, diamond=12780, energy=180,
  coin_buy_times=2`；`karos.plane_level=2`；背包 `23101/23102/23106` 各 1；
  `build/libgame_fix28.so` md5 仍 `91bfbc53519fe128f5caaf21659719cc`。
- 未做：`0x3a06→0x3a07`（选飞机）、`0x3a31→0x3a32`、`0x3a33`；`airport_nature` /
  `plane_equip_*` 装配外观表；技能冷却跨重连保持（当前为会话状态）。

---

## 2026-12-19 B5 转生真实规则（schema 仍 v40；原 UI 角色面板/成长/道馆同步验收）

### 客户端证据（反编译 + 阈值）

- `xml/role_level_exp` 共 600 行（1–600，600 级 `37,403,132,873`）；`TK_RoleData::getExpByLevel`
  / `getExpByExp` / `getLevelByExp` 都读它。
- 硬编码阈值：`PM_LayerFormationTrainerEquip::onResetWnd` 只在 `getLevel() < 301`
  （`0x12d`）显示转生入口且 `canTrainerRevive()`=`getCanRoleRank()==1`；
  `PM_LayerMainTrainerRank::onResetWnd` 等级行用 `level % 300`（300 显示 300/300），
  三行条件是 `battleNormal/needNormal`、`level%300/needLevel`、`megaGer/needGer`；
  `TK_LayerRoleDetail::onResetWnd` / `PM_NodeGerRankUpNewPanel` 有 `level < 601`
  （`0x259`）分支。`PM_LayerMainRoleInfo` / `TK_LayerRoleInfoHeader` 画角色等级；
  `PM_LayerFormationMain` 队伍槽用角色等级判 20/40/60 级开启。
- `TK_RoleData::onServerMsgRecv @0x1e3bbd8`：`0x277B -> sc_role_update_level
  @0x1f3423c` 读 `u16` 写 `+0x68`；`0x277C -> sc_role_update_exp @0x1f31c98` 读 `u64`
  写 `+0x70`；都是纯 push。`cs_version 0x300E` 格式 `u8 result(=1) + u16 等级上限`。
- `PM_LayerMainTrainerRank::onServerMsgRecv` 收 `0x27B6` 后若 `getRoleRank()!=0`
  调 `PM_FunctionManager::goFunction(this, 0x12d)` 回主城。

### 服务端改动

- `include/pkq/catalog.hpp`：新增 `kRoleBaseMaxLevel=300`、
  `kRoleRankLevelBonus=300`、`kRoleLevelTableMax=600` 与 `RoleLevelCapForRank(rank)`
  （`min(300 + 300*rank, 600)`）；`kMaxLevel=50` 保留给精灵 `AddGerExp`/`TotalExpToLevel`。
- `include/pkq/domain.hpp` / `src/domain.cpp`：`Role::LevelCap()` 返回
  `RoleLevelCapForRank(role_rank)`；`Role::AddExp` 的 while 条件由 `level < kMaxLevel`
  改为 `level < cap`（`AddGerExp` 不动，仍 50 级）。
- `include/pkq/world.hpp`：`kRoleRankNeedLevel = kRoleBaseMaxLevel`（300）；新增推送
  常量 `kScRoleUpdateLevel=0x277B`、`kScRoleUpdateExp=0x277C`。
- `src/world.cpp`：`OnVersion`（`0x300E`）写动态上限：`RoleOf(session)` 为空时报
  300，否则 `role->LevelCap()`（rank1 报 600）；`OnRoleDoTransmigration` 成功分支
  改 `role_rank += 1; level = 1; exp = 0; SaveRole`，随后在回包前 pre-push
  `0x277C {u64 0}`、`0x277B {u16 1}`（先 exp 后 level），日志改
  `role do_transmigration role=%lld rank 0 -> %u level 300 -> 1 cap=%u`。
- `src/main.cpp`：`--self-test` 新增上限自检（rank0=300、rank1=600、rank2 夹 600；
  rank0 299→300 后继续加经验仍 300；rank1 599→600 后继续加经验仍 600）。
- 无 schema 变更（仍 **v40**）；无客户端 file 改动（`build/libgame_fix28.so` md5
  `91bfbc53519fe128f5caaf21659719cc`）。

### 测试

- `tools/vertical_slice.py`：`Client.call` 推送缓冲加入 `0x277B/0x277C`；
  `cs_version` 断言 `result!=0 and maxLevel==300`；`0x27B7` 断言 `need_level==300`；
  拒绝转生后断言 `level==1 / exp==0 / rank==0 / chapter11 锁`；新增登录后
  `cs_version` 仍 300 断言。两个 fresh DB 各 **304** 条 `ALL CHECKS PASSED`。
- `tools/persistence_check.py`：阶段 34 播种 `level=300, exp=123`，断言面板
  `slots[3]==300`，转生后 `level=1/exp=0` 与 pre-push `0x277B=1 / 0x277C=0`，
  `cs_version` 600，SIGKILL 后 `db=(1,1,0)`、`wire=(1,1,0)`、`cap=600`、道馆 11
  state 2；新增 phase 52：真实 `0x27E6` 扫荡经验验证 rank0 299→300 封顶、rank1
  599→600、600 级表顶与 SIGKILL 后 `(rank=1, level=600, exp=23, cs_version=600)`。
  总 **207** 条 `ALL CHECKS PASSED`。build / self-test / ctest 1/1 全绿。

### arm64 原 UI 验收（2026-12-19，AVD 1080×2340，无 Frida 伪造回包/删节点）

- 备份 `data/pkq.db` → `/tmp/pkq_b5_before.db`；播种 role 1
  `level=300, exp=123, role_rank=0`（`dungeon_clear 30001` 3★、`dojang_clear` 1–10
  已存在）；重启 12381 新 build；冷启动 `M5 PASS (error get=0)`。
- 原入口：主城顶栏 `等级 300 / 99%`（`b5_role_panel_before_20261219.png`）→
  `队伍(94,2119)` → 训练师头像 `(81,272)`（首轮教学浮层需先点「点击继续」/高亮项）
  → `转生(287,1167)` → `PM_LayerMainTrainerRank` 显示
  `角色等级达到300级 (300/300)`、`拥有0个3转精灵 (0/0)`、`通关普通副本第100章 (27/1)`
  三行全勾（`b5_trainer_rank_before_20261219.png`）→ 点 `转生(540,1737)` 发
  `0x27b5 -> 0x27b6`。日志：
  `[world] role do_transmigration role=1 rank 0 -> 1 level 300 -> 1 cap=600`、
  `cmd=0x27b5 in=0B -> out=4B`、`pre-push cmd=0x277c out=8B`、
  `pre-push cmd=0x277b out=2B`。
- 即时同步：不重登回主城顶栏 `等级 1 / 0%`（`b5_after_transmigration_20261219.png`）；
  个人信息 `(100,300)` 显示 `等级:1 / 经验:0/10`（`b5_role_info_after_20261219.png`）；
  精灵成长面板（队伍→妙蛙种子→升级）队伍槽 20/40/60 级回到「XX级开启」锁定态
  （`b5_growth_panel_after_20261219.png`）；道馆 `试炼(798,2119)` → `道馆(540,750)`
  上滑第 11 烟墨仍「挑战」、第 12 绿岭 `通关转生后普通副本第30章解锁`
  （`b5_dojang_ch11_20261219.png`）。
- 重启：服务端重启 + 客户端冷启动 `M5 PASS (error get=0)`，主城顶栏仍
  `等级 1 / 0%`（`b5_role_panel_after_restart_20261219.png`），`adb logcat` 无
  `SIGSEGV`/`Fatal signal`。
- 实测坐标写入 `tools/coords.json`：`main_city.team/proving`、`formation_main`、
  `trainer_equip_panel`、`trainer_rank_panel`、`proving_panel`、`dojang_panel`、
  `flow_b5_transmigration`、`flow_b5_dojang`。
- DB 终态：schema **v40**；role 1 `level=1, exp=0, role_rank=1, gold=48236974,
  diamond=12780, energy=180, coin_buy_times=2`；`dojang_clear` 1–10。


---

## 2026-12-19 B6 概率公示面板（schema 仍 v40；只读原 UI 验收）

### 反编译与协议形状

- `PM_RateManager`：`cs_rate_info 0x5B69 -> sc_rate_info 0x5B6B`（`u16 n` +
  `n×{u8 classId, string name}`）；`cs_rate_class 0x5B6C -> sc_rate_class 0x5B6F`
  （请求 `u8 classId`；回复 `u8 classId + u16 groupCount`，每组
  `{u32 groupId, string groupName, u16 itemCount, item×{u32 itemId, string itemName,
  u16 probability, u32 count, u8 type}}`）；`cs_rate_search 0x5B70 -> sc_rate_search 0x5B71`
  （请求 `{u16 count, u32 ids[count], string keyword}`；回复回显 count/ids/keyword 再发
  `u16 groupCount + groups`）。
- 客户端显示：`PM_NodeRateItemUnit::onResetWnd` 把 `probability * 0.01` 拼成 `%g%%`
  （万分比）；`itemId!=0 && type==1` 取 `ItemManager` 模板名，`itemId!=0 && type!=1`
  取 `TK_GerManager` 模板名，`itemId==0` 直接用字符串；`count>0` 时追加 `*count`。
  `PM_NodeRateGroupUnit` 的 `groupId!=0` 取 `xml/item` 模板名，`0` 用字符串。
- 响应 cmd 不是全 +1：`ResponseCommandFor` 必须把 `0x5B69 -> 0x5B6B`（+2）和
  `0x5B6C -> 0x5B6F`（+3）；`0x5B70 -> 0x5B71` 保持 +1。已加到 `frame.hpp` 与
  `main.cpp --self-test`。

### 服务端改动

- `include/pkq/world.hpp`：`kCmdRateInfo=0x5B69` / `kCmdRateClass=0x5B6C` /
  `kCmdRateSearch=0x5B70` 与 `OnRateInfo/OnRateClass/OnRateSearch` 声明。
- `src/world.cpp`：`HandleCommand` 三条分支；匿名命名空间新增只读表模型
  `RateRow/RateGroup/RateClass/RateTier` 与 `BuildRateClasses`，以及
  `RateItemPool`（同星/放宽）、`RateSpiritPool`、`AddUniformRateRows`（均分 10000，
  余数给前几行）、`AddGachaStarGroup`（权重×100 → 万分比）、`RateGroupTitle/RateRowTitle`、
  `LowerAscii`、`WriteRateGroup`。
  * 4 类：`1 扭蛋概率`（6 组按 `BoxStarForDraw` 权重）、`2 装备礼盒`（11..17 同星
    Type50..55 池）、`3 精灵蛋`（21..26 每组单行 `100%` 标 `N种等概率`）、
    `4 其他礼盒`（70..76 Type94/95 池、134..137 Type95、158..161 Type94、21510
    `金币*1000`）。
  * `OnRateSearch` 回显请求 ids/keyword，再按组名/行名大小写不敏感子串或请求 ids
    过滤所有 class 的组（空 keyword 返回全部）；未知 class id 回空组并回显 id。
- 无 schema/持久化改动（仍 **v40**），无客户端 `.so` 改动。

### 测试

- `tools/vertical_slice.py`：新增 `CMD_RATE_*`、`rate_info/rate_class/rate_search`
  与 B6 4 条断言（4 类名+扭蛋权重、礼盒池行/万分比求和/金币箱、搜索 `"1"`/无命中/按 id
  过滤+未知 class、只读快照不变）；`Client.call` 映射补 `0x5B69→0x5B6B`、
  `0x5B6C→0x5B6F`。两个 fresh DB 各 **308** 条 `ALL CHECKS PASSED`。
- `tools/persistence_check.py` 仍 **207** 条 `ALL CHECKS PASSED`；build / `--self-test`
  / ctest 1/1 全绿。

### arm64 原 UI 验收（2026-12-19，AVD 1080×2340，无 Frida 伪造回包/删节点）

- 备份 `data/pkq.db` → `/tmp/pkq_b6_before.db`；未改设备库；重启 12381 新 build
  （pid 81951，日志 `/tmp/pkq_srv.log`），冷启动 `bash tools/m5_launch.sh` →
  `M5 PASS (error get=0)`。
- 原入口：主城底部快速入口行点翻页 `(1012,1938)`，点 `概率查询 (890,1938)` →
  `PM_LayerRateMain`「道具概率查询」。日志：
  `[world] rate info classes=4`、`[net] session 1 cmd=0x5b69 in=0B -> out=59B`、
  客户端自动请求 `[world] rate class id=1 groups=6 rows=21`、
  `[net] session 1 cmd=0x5b6c in=1B -> out=789B`。
- 面板（`artifacts/b6_rate_panel_20261219.png`）：左侧 4 类 tab；首类显示
  `精灵扭蛋（物品抽）` 的 `5星精灵 5% / 4星精灵 25% / 3星精灵 70%`、钻石抽 75/25、
  装备物品抽 25/35/25/10/5、装备钻石抽 30/40/20/10、训练师物品抽 35/35/20/10、
  训练师钻石抽 35/35/30，全部与 `BoxStarForDraw` 一致。
- 切换 `装备礼盒 (155,410)` → 日志 `rate class id=2 groups=7 rows=132`、`0x5b6c out=1775B`；
  截图 `artifacts/b6_rate_equip_20261219.png` 显示 `1星装备箱` 18 行
  `5.55/5.56%` 与 `2星装备箱` 等组。
- 切换 `其他礼盒 (154,598)` → `rate class id=4 groups=16 rows=461`、`out=6130B`；
  截图 `artifacts/b6_rate_other_20261219.png` 显示 `五星训练师装备箱`（23 行
  `4.34/4.35%`）与 `四星训练师装备箱`。
- 搜索：点输入框 `(395,2000)`，`adb shell input text 1` 后原 `CCEditBox` 弹原生
  EditText 浮层（顶部白框）；点 IME 勾 `(1004,2141)` 提交，键盘隐藏且底部输入框显示 `1`；
  点 `查询 (885,1990)` → 日志 `[world] rate search ids=6 keyword="1" groups=4 rows=21`、
  `[net] session 1 cmd=0x5b70 in=29B -> out=404B`；截图
  `artifacts/b6_rate_search_20261219.png` 出现左侧「搜索结果」tab，4 组/21 行：
  `1星装备箱`（18 行 5.55/5.56%）、`2星精灵蛋`（`2星精灵（212种等概率）100%`）、
  `6星精灵蛋`（`6星精灵（170种等概率）100%`）、`金币*1000`
  （`金币*1000 100%`）。
- 全程 `adb logcat` 无 `SIGSEGV`/`Fatal signal`；无 DB 写入（role 1 状态未变）。
- 实测坐标写入 `tools/coords.json`：`main_city.quick_page_toggle/rate_entrance`、
  `rate_panel.class_gacha/class_equip/class_eggs/class_other/search_field/search_button/
  ime_done/back`、`flow_b6_rate`；截图 `artifacts/b6_entrance_20261219.png`、
  `b6_rate_panel_20261219.png`、`b6_rate_equip_20261219.png`、
  `b6_rate_other_20261219.png`、`b6_rate_search_20261219.png`。

---

## 2026-12-19 C1 批 6 收尾全量回归（ARM64 清单最后一项）

**结论**：C1 通过，A/B/C 清单收口（B7 仅保留后续新玩法规则项）；无服务端/客户端
代码改动，schema 仍 **v40**，终态设备库恢复为 B6 结束态。

### 1. 收口审计（动手前）

- B 区冻结：B7 只是“以后每个新玩法按协议断言 + 一次 arm64 原 UI 验收走”的规则项，
  不是具体待办；B4 的 `0x3a06→0x3a07`（选飞机）、`0x3a31→0x3a32`、`0x3a33` 与装配表
  仍为已知非阻塞未做项；B3 三个不可达入口（`PM_LayerKingRaceGroup` /
  `TK_LayerHornMain` / `PM_PkqBookMain`）继续保留证据。
- `python3 tools/stub_report.py --log /tmp/pkq_srv.log --top 60`：命令 1254（已实现 166 /
  桩 1088）；日志 414 请求 / 218 不同 cmd / 155 命中桩，最高仅 4 次
  （`0x4fb1 cs_panicbuy_info`），其后 `0x5cf9 cs_punch_info` 3、`0x5e25`
  `cs_evilIrrupt_time` 3、`0x484f cs_titleboss_welcome` 2、`0x4cf7 cs_candy_rank` 2、
  `0x5c31 cs_rushTower_time` 2、`0x6019 cs_vipCustom_info` 2、`0x607d`
  `cs_pkqBook_shortInfo` 2，均为被动信息帧，无高命中核心桩。
- 改前基线：`cmake --build build -j8` / `./build/pkq-server --self-test` / ctest 1/1 /
  `vertical_slice` 两个 fresh DB 各 **308** `ALL CHECKS PASSED` /
  `persistence_check` **207** `ALL CHECKS PASSED`；设备库已备份
  `/tmp/pkq_c1_before.db`；`build/libgame_fix28.so` md5
  `91bfbc53519fe128f5caaf21659719cc` 未变。

### 2. arm64 原 UI 逐屏回归（2026-12-19，1080×2340，无 Frida 伪造回包/删节点）

- 冷启动 `bash tools/m5_launch.sh` → `M5 PASS (error get=0)`，
  `TK_SceneMain::init loading time 0.894702`；`adb logcat` 0 SIGSEGV。
- 逐屏路径（原始入口）：主城→活动 `(418,466)` 默认招财页 / 体力泉水 `(306,394)`，
  返回 `(995,222)` → 扭蛋 `(428,970)` 原 `PM_LayerNewEgg`（0x2ee7/0x2eef/0x2eeb），
  返回 `(995,246)` → 冒险 `(540,2119)` 原 `PM_LayerAbsolvedIland`（第7/6/5章），
  第6章 `(540,1100)`→副本列表→口呆花节点 `(760,760)`→3★详情（扫荡/决斗），
  关闭 `(988,770)`+返回 `(1003,390)`+主城 `(540,2119)` → 试炼 `(798,2119)`→
  世界BOSS `(540,340)` / 返回 `(1000,225)`；道馆 `(540,750)` / 返回 `(990,235)` →
  队伍 `(94,2119)`→训练师头像 `(81,272)`→转生条件页 `(287,1167)`（关闭 `(1008,563)`）→
  个人信息 `(100,300)`→换头像 `(176,1457)`→头像框 `(316,878)`（关闭 `(1000,602)`/
  `(997,591)`）→培育室 `(631,1938)`（返回 `(1000,246)`）→概率公示（翻页 `(1012,1938)`
  → `(890,1938)`，返回 `(1000,255)`）→背包 `(282,2119)`（返回 `(990,260)`）→
  任务 `(829,466)`（关闭 `(1026,472)`）→签到 `(692,466)`（关闭 `(1026,488)`）→
  邮箱 `(100,1828)`（关闭 `(1024,333)`）。
- 真实战斗：第6章口呆花 `30058` 详情点决斗 `(744,1476)` 发 `0x27de in=3B -> out=255B`，
  日志 `[world] battle role=1 dungeon=30058 chapter=1006 seed=4294967298 win=1` /
  `stars=3 exp=101 gold=101 rounds=2 hp=1458/1459`；原战斗动画后胜利结算 3★
  （训练师经验 101 / 金币 101），点确定 `(317,1607)` 回副本页；体力 180→179、
  `dungeon_attempt.used=1`、role 升到 `level=3 exp=27 gold=48237075`。
- 等级门槛：B5 转生后 `level=1`，点赛场 `(984,2119)` 弹“角色等级达到10时开启赛场”，
  点宝典 `(760,1938)` 弹“角色等级达到60级时开启宝典”，无崩溃；这是原生门槛，不是回归。
- 录屏：`artifacts/c1_walkthrough_20261219.mp4`（180s，服务重启 + 冷启动登录→上述各入口），
  截图 `artifacts/c1_*_20261219.png`（19 张）。
- 服务端重启 + 客户端冷启动 `bash tools/m5_launch.sh` → `M5 PASS (error get=0)`，
  主城顶栏 `等级 3 / 99%`、`体力 179/120`；DB 保持 level=3 / exp=27 /
  gold=48237075 / energy=179、30058 `used=1`，证明战斗结果跨重启持久化。

### 3. 坐标、部署脚本与终态恢复

- `tools/coords.json` 新增 C1 实测：`main_city` 的 gacha/adventure/bag/pvp_menu/task/
  dsign/mail/gerbook、`egg_panel`、`chapter_island`（chapter7/6/5）、`dungeon_list`
  （chapter6_dungeon8/chapter7_dungeon1/back）、`dungeon_detail`（sweep/duel/close）、
  `battle_result.confirm`、`world_boss_panel`、`brood_panel`、`bag_panel`、`task_panel`、
  `dsign_panel`、`mail_panel` 及已有面板补的 close/back。当前 `highest_stage=6` 地图不
  再出现旧第 1 章坐标 `(660,1480)` / `(990,275)`（实测 (990,275) 不触发返回，
  当前列表返回是 `(1003,390)`）；旧坐标仍保留在 M8/NEXT_STEP 历史记录。
- 新增 `tools/deploy.sh`：`cmake --build build -j8` + `--self-test` + ctest，按
  `--port/--db/--log` 停旧进程、`nohup` 启动并等端口就绪，写 pid 到 `${LOG%.*}.pid`；
  可选 `--cold-start` 调 `tools/m5_launch.sh`（要求 port 12381）。已在 `/tmp/c1_deploy.db`
  + 12384 与 12381 上验证。
- 收尾恢复：回归中写库后，停服删除 `data/pkq.db-wal/-shm` 并从
  `/tmp/pkq_c1_before.db` 恢复（首次未删 WAL 导致旧写回放，已清干净）；
  `tools/deploy.sh --no-build` 重启 12381，DB 验回 role_rank=1 / level=1 / exp=0 /
  gold=48236974 / diamond=12780 / energy=180 / coin_buy_times=2（`dungeon_clear 30058`
  为历史已有行）；再次 `bash tools/m5_launch.sh` → `M5 PASS (error get=0)`，无 SIGSEGV。
- 改后基线复核（最终状态）：`cmake --build build -j8` / `--self-test` / ctest 1/1 /
  `vertical_slice` 两个 fresh DB 各 **308** / `persistence_check` **207** 全绿；
  schema v40；`build/libgame_fix28.so` md5 未变。

---

## 2026-12-19 B4 尾 选飞机 / 解锁 / 特殊飞机状态（schema v41；原 UI 真机验收）

**结论**：B4 留下的三个相邻命令 `0x3a06→0x3a07`、`0x3a31→0x3a32`、`0x3a33` 已实现并完成
arm64 原 `PM_LayerUnionPlaneSign` 验收；schema 从 v40 升到 v41，基线 **vs 309 ×2 / pc 208**。
`build/libgame_fix28.so` md5 仍 `91bfbc53519fe128f5caaf21659719cc`。

### 1. 反编译帧形状

- `cs_carlos_plane_select 0x3a06`：请求 `u8 planeID` → `sc_carlos_plane_select 0x3a07
  {u8 status}`（0 = 生效/客户端静默，1 = 拒绝 toast）；`PM_LayerUnionPlaneSign::onSelectClick
  @0x1880bd4` 带 `getValidTimeByID` 守卫（`0 < validTime <= serverTime` 直接 return）与
  `getSepcailDisplayType` 判定。
- `cs_carlos_plane_change_plane 0x3a31`（Ghidra `0140b1dc`）：请求 `u64 itemUID`（客户端
  `ItemManager::getItemEntityUID(*(u32*)(this+0x3e0), 1)`）→ `0x3a32 {u8 status}`；
  1 = 成功（`PM_LayerUnionPlaneSign::onServerMsgRecv` 播解锁动画并接着发 `0x3a06`），
  2..5 = 错误 toast。`0x3a32` 1 成功 / 2 无道具 / 3 未知钥匙 / 4 已拥有。
- `0x3a33` server→client：`{u16 n, n×{u8 planeID, u32 validTime}, u8 specialDisplayType}`；
  `-1` 永久；空表 3B、1 条 8B。`PM_KarosManager::onServerMsgRecv` 写 `+0x140`
  `std::map<signed char,int>` 与 `+0x210`；`+0x1f8`=当前飞机模板 id、`+0x244`=max aircraft。
- 面板成员关键偏移：`+0x410`=页签（1=卡洛斯/2=飞机）、`+0x415`=已 moveSelect、`+0x3e4`=
  当前选中飞机 id；左列 `PM_NodeAirPlaneIcon` 顺序 55..12,11,9,8,7,10,6（id 11 在 i=44）；
  关键 raw 坐标：顶页签 `(326,369)`、左列滚后点 id11 `(94,1931)`、`7日体验`
  `(906,1830)`、`永久期限` `(906,1687)`、左列图标中心 x=94。

### 2. 服务端 / schema v41

- `include/pkq/domain.hpp`：`KarosState` 新增 `std::map<uint16_t,int64_t> plane_valid` 与
  `uint8_t special_display_type = 0`。
- `include/pkq/world.hpp`：新增 `kCmdKarosPlaneSelect=0x3A06` / `kScKarosPlaneSelect=0x3A07` /
  `kCmdKarosPlaneChange=0x3A31` / `kScKarosPlaneChange=0x3A32` / `kScKarosPlaneState=0x3A33`、
  状态码/期限常量，以及 `OnKarosPlaneSelect` / `OnKarosPlaneChange` / `PushKarosPlaneState`；
  `include/pkq/frame.hpp` 显式映射 `0x3A06→0x3A07` / `0x3A31→0x3A32`；`src/main.cpp
  --self-test` 新增两条映射断言。
- `src/repository.cpp` schema **v41**：v40→v41 幂等迁移（`PRAGMA table_info(karos)` 检查后
  `ALTER TABLE karos ADD COLUMN special_display_type INTEGER NOT NULL DEFAULT 0`；
  `CREATE TABLE IF NOT EXISTS karos_plane(role_id, plane_id, valid_time, PRIMARY KEY(role_id,
  plane_id))`）；`LoadKaros`/`SaveKaros` 读写展示飞机与 `karos_plane`。
- `src/world.cpp`：dispatch 加两 case；`OnKarosPlaneSelect` 校验当前 `plane_level` 或已解锁
  未过期飞机后写 `special_display_type`、落库、回 `0x3a07` + `PushKarosPlaneState`；
  `OnKarosPlaneChange` 跳过 20007/20008 与 id<7 后按 `need.item_id` 匹配钥匙，
  `limit==1` 叠加 7 天（`max(old, now) + 7d`）、其余永久 `-1`，重复永久返回 4；
  `PushKarosPlaneState` 清理过期/无模板行、推 `0x3a33`；`OnKarosInfo` 末尾刷新（登录
  `cs_carlos_info` 即收状态，重连不丢）。
- `protocol.yaml`：`cs_carlos_plane_change_plane`、`cs_carlos_plane_select` 的
  `response_fields` 改为 `['ReadUINT8']`。

### 3. 断言与测试

- `tools/vertical_slice.py`：新增 `CMD_KAROS_PLANE_*` / `SC_KAROS_PLANE_*`、
  `KAROS_PLANE_*`、`read_karos_plane_state` 与 B4 尾 7 项 tail_checks（chg7/sel7/sel2/
  chg30/chg_perm/sel9/chg7b，覆盖 7 天/永久/已拥有/未知钥匙/选飞机/状态推送/重连保持）；
  fresh DB 两个各 **309** `ALL CHECKS PASSED`。
- `tools/persistence_check.py`：`SCHEMA_VERSION=41`；phase 51b 断言解锁 7d+永久 → 选 9 →
  DB `karos_plane == [(9,-1),(11,exp7p)]`、`special_display_type == 9` → SIGKILL 重启后
  `0x39d7` 触发的 `0x3a33` 仍带 9/11 且再选 11 成功；v38→v41 迁移断言同步；总 **208**。
- build / `--self-test` / ctest 1/1 全绿。

### 4. arm64 原 UI 验收（无 Frida 伪造回包/删节点）

- 备份 `data/pkq.db` → `/tmp/pkq_b4tail_before.db`；临时 seed role1 `level=40`、
  `karos.plane_level=6`，插入 `20085/20093/21040/20054` 各 1；停服清 `-wal/-shm` 后重启
  12381，`bash tools/m5_launch.sh` → `M5 PASS (error get=0)`。
- `tools/frida_goto_plane.py --wait 4` 打开原 `PM_LayerUnionPlaneSign`；点顶页签
  `(326,369)` 切飞机页（`+0x410` 2→1，标题显示 时光机/泡泡神）；左列上滚到 id 11 可见，
  点 `(94,1931)` → hook 得 `onPlaneSelect id=11` → `moveSelect plane=11`，截图
  `artifacts/b4tail_scrolled_target_20261219.png`、`artifacts/b4tail_sel11_ui_20261219.png`
  （显示 泡泡神 / 移动速度提高300%。/ 永久期限 1/1 / 7日体验 1/1）。
- 点 `7日体验 (906,1830)`：hook `onLimitActiviteClick` → `moveSelect plane=6`、
  `moveSelect plane=11`；日志 `[world] karos plane change role=1 uid=20093 item=20093
  plane=11 status=1 valid=1798292237`、`cmd=0x3a31 in=8B -> out=1B`、`push cmd=0x3a33
  out=8B`、`karos plane select role=1 plane=11 status=0 special=11`、`cmd=0x3a06 in=1B ->
  out=1B`；截图 `artifacts/b4tail_7d_unlock_20261219.png`。
- 点 `永久期限 (906,1687)`：hook `onActiviteClick` → `moveSelect plane=11`；日志
  `[world] karos plane change role=1 uid=20085 item=20085 plane=11 status=1 valid=-1`、
  `0x3a31 in=8B -> out=1B`、`push cmd=0x3a33 out=8B`、`karos plane select ... status=0
  special=11`；面板显示驾驶中且无倒计时/按钮，截图
  `artifacts/b4tail_perm_unlock_20261219.png`。
- 补充实证复用：`uid=21040 item=21040 plane=8 status=1 valid=-1`、`uid=20054 item=20054
  plane=9 status=1 valid=-1`、重复 key `status=4 plane=0 valid=0`。

### 5. 收尾与终态

- 停 12381 服务端，删 `data/pkq.db-wal`/`-shm`，从 `/tmp/pkq_b4tail_before.db` 恢复
  `data/pkq.db` 并重启；日志 `[db] schema at version 41 (was 40)`；当前 pid 73628，
  日志 `/tmp/pkq_srv.log`。
- 终态查询：`pragma user_version=41`；role1 `level=1 exp=0 role_rank=1 gold=48236974
  diamond=12780 energy=180 coin_buy_times=2`；`karos` `plane_level=2
  special_display_type=0`；`karos_plane` 0 行；临时钥匙已随恢复清掉。


## 2026-12-19 B4 尾 2 飞机装配 / 改装（schema v42；原 UI 真机验收）

**结论**：`PM_PlaneEquipManager` 四个命令 `0x5b05/0x5b07/0x5b0b/0x5b0d` 已实现并完成
arm64 原 `PM_LayerUnionPlaneSign` → `PM_LayerPlaneEquipList` 验收；schema 从 v41 升到 v42，
基线 **vs 310 ×2 / pc 209**；`build/libgame_fix28.so` md5 仍
`91bfbc53519fe128f5caaf21659719cc`。

### 1. 反编译帧形状

- `cs_plane_equip 0x5b05`：请求 `{u16 planeID, u16 slot, u64 itemUID, u16 oldPlaneID}`
  （`protocol.yaml` 补第 4 个 `unsigned short`）；`sc_plane_equip 0x5b06`：`u8 status`，
  成功 status=0 时追加 `{u16 planeID,u16 slot,u64 itemUID}`（13B）。
- `cs_plane_down_equip 0x5b07`：`{u16 planeID,u16 slot}` → `0x5b08` 同样 13B 成功帧；
  `cs_plane_equip_info 0x5b0b` 空请求 → `0x5b0c` `{u16 n, n×{u16 planeID,u16 slots,
  slots×{u8 slot,u8 state,u64 itemUID}}}`（50×44+2=2202B）。
- `cs_plane_equip_compose_batch 0x5b0d`：`{u8 mode, u64 itemUID}` → `0x5b0e {u8 status}`
  （0 成功/2 金币不足/3 非法/4 数量不足）；mode 0 单合 5→1，mode 1 按选中项
  `Star/SubStar` 分组所有未装备 Type-105 栈。
- **客户端崩溃与守卫**：`PM_NodePlaneEquipUnit::setData` 用 `getItemPlaneID()` 查
  `plane_equip_sign` 的 `plane_icon` 并传给 `createSpriteFrame`，表仅 6..55 行；对 1..5
  模板下发装备槽或接受装备会空指针 SIGSEGV（真机 plane 2 复现）。服务端
  `WritePlaneEquipInfo` / `OnPlaneEquip` / `OnPlaneDownEquip` / `OnPlaneEquipInfo` 均以
  `FindPlaneEquipSign` 守卫。

### 2. 服务端 / schema v42

- `catalog`：新增 `AirportNatureProto` / `PlaneEquipSignProto` / `PlaneEquipCombineProto`
  与 `ItemProto::sub_star`；解析 `xml/airport_nature` 55 行、`plane_equip_sign` 50 行、
  `plane_equip_combine` 24 行（末字节 U+FFFD 用 `strtoul` 数字前缀）。
- `domain`：`KarosState::plane_equip` `map<pair<u16,u8>,u32>`；`repository` schema v42 新建
  `plane_equip(role_id, plane_id, slot, item_id, PRIMARY KEY(role_id, plane_id, slot))`，
  v41→v42 幂等迁移 + `LoadKaros`/`SaveKaros`。
- `world`：`OnPlaneEquipInfo` 清理失效行并回 2202B；`OnPlaneEquip` 校验槽/模板/道具、
  同槽幂等、移动时清同道具其他槽、`SaveRole`、回 `0x5b06` + `pre-push 0x5b0c`；
  `OnPlaneDownEquip` 空槽成功、有删除时 `pre-push 0x5b0c`；`OnPlaneEquipComposeBatch`
  扣 `coin_use×groups`、`ConsumeItem` + `GrantRewards`（type=1）+ `SaveRole` + 推送
  `0x297b/0x2975/0x2976` 与钱包。`frame.hpp` + `--self-test` 加 `0x5B05→0x5B06` 等 4 条映射。

### 3. 断言与测试

- `vertical_slice` B4 tail 2：50 模板×4 槽 info 初始形状、equip/move/幂等/坏槽/坏道具/
  plane 2 拒绝、已装备不可合成、down、mode 0 单合、mode 1 双组、重复合成 status 4、
  重连保持、贫穷 status 2；两个 fresh DB 各 **310** `ALL CHECKS PASSED`。
- `persistence_check`：`SCHEMA_VERSION=42`；phase 51c 校验 equip + compose 后 DB
  `plane_equip == [(6,2,23201)]`、背包/金币/推送，SIGKILL 重启后 `0x5b0b` 保持；v38→v42
  迁移检查 `plane_equip` 表存在且 0 行；总计 **209**。
- build / `--self-test` / ctest 1/1 全绿。

### 4. arm64 原 UI 验收

- 备份 `data/pkq.db` → `/tmp/pkq_planetest_before.db`（v41，无 `plane_equip` 表）；
  停旧服，删 WAL，临时 seed `karos.plane_level=6` 与 Type105 `23201×5/23202×5/23203×1`；
  重启 12381 迁移到 v42，`bash tools/m5_launch.sh` → `M5 PASS (error get=0)`。
- `frida_goto_plane.py --wait 4` 打开原 `PM_LayerUnionPlaneSign`（时光机面板四槽可见）；
  点左上槽 `(190,1610)` 打开原 `PM_LayerPlaneEquipList`；点卡 `(480,400)` 选 23201，
  点装备 `(962,2006)` → 日志 `plane equip role=1 plane=6 slot=1 item=23201 old_plane=0
  status=0 changed=1`、`cmd=0x5b05 in=14B -> out=13B`、`pre-push cmd=0x5b0c out=2202B`，
  槽位绘制道具图标（`artifacts/b4tail2_equipped_20261219.png`）。
- 再点槽 `(190,1610)` 打开列表点卸下 `(962,2006)` → `cmd=0x5b07 in=4B -> out=13B`、
  `pre-push 0x5b0c`，槽位回空；DB `plane_equip` 空。
- 选 23202 点单合 `(523,2149)` → `plane compose role=1 mode=0 item=23202 groups=1
  cost=500000 status=0`、`cmd=0x5b0d in=9B -> out=1B`、`pre-push 0x297b/0x2975`；DB
  23202 消失、23302=1、金币 -500,000。截图 `artifacts/b4tail2_slots_20261219.png`、
  `b4tail2_equip_list_20261219.png`、`b4tail2_equipped_20261219.png`、
  `b4tail2_down_20261219.png`、`b4tail2_compose_after_20261219.png`。
- 批量合成（mode 1）在原 UI 按钮不发包：客户端 `闲置数量/最大消耗` 按 ItemData 行数
  统计，MVP 同 itemID 堆叠为单个 ItemData（1 行）显示 1/0；mode 1 由协议断言覆盖。

### 5. 收尾与终态

- 停 12381、删 `data/pkq.db-wal`/`-shm`，从 `/tmp/pkq_planetest_before.db` 恢复
  `data/pkq.db` 并重启；日志 `[db] schema at version 42 (was 41)`；当前 pid 97871，
  日志 `/tmp/pkq_srv.log`。
- 终态：`pragma user_version=42`；role1 `level=1 exp=0 role_rank=1 gold=48236974
  diamond=12780 energy=180 coin_buy_times=2`；`karos.plane_level=2
  special_display_type=0`；`plane_equip` 0 行；背包仅 23101/23102/23106 各 1，无临时
  Type105 道具；`build/libgame_fix28.so` md5 未变。


## 2026-12-20 B4 尾 3 技能冷却 / 战场剩余命令 / Type-105 拆行（schema v43；arm64 原 UI 验收）

**结论**：三刀一起落地并验收：① `plane_skill_cd` 让飞机技能冷却跨重连/服务重启保持；
② `PM_KarosManager` 剩余 7 条命令 `0x39ed/0x39ef/0x39f6/0x39f7/0x39f9/0x39fd/0x3a04`
补齐；③ Type-105 背包按份拆 1-count 行 + `0x2984` 全量刷新，原
`PM_LayerPlaneEquipList` 的闲置/最大计数与“批量合成”按钮恢复可用。schema 从 v42 升到
v43，基线 **vs 311 ×2 / pc 210**；`build/libgame_fix28.so` md5 仍
`91bfbc53519fe128f5caaf21659719cc`。

### 1. 技能冷却持久化（schema v43）

- `include/pkq/domain.hpp`：`Role::KarosState` 新增 `std::map<uint16_t,uint32_t>
  plane_skill_cd`（按 `skill_id` 键，避免解锁顺序/最高等级变化串冷却）；删
  `KarosPlaneState::skill_use_time`。
- `src/world.cpp`：`KarosSkillRows` 从 `role.karos.plane_skill_cd` 读冷却，过期项
  `erase` 并置 `karos_dirty`；`PushKarosSelf`/`OnKarosSelf` 写真实技能行并在 dirty 时
  `SaveRole`；`OnKarosUsePlaneSkill` 成功后写 `plane_skill_cd[row->skill_id] = use_time`、
  `karos_dirty=true`、`SaveRole`，冷却判断改用 `row->use_time > now`。
- `src/repository.cpp`：`kSchemaVersion = 43`；v42→v43
  `CREATE TABLE IF NOT EXISTS plane_skill_cd(role_id, skill_id, use_time,
  PRIMARY KEY(role_id, skill_id))`；`LoadKaros`/`SaveKaros` 读写（Save 先按 role
  清空再插入）。
- 断言：`tools/persistence_check.py` `SCHEMA_VERSION=43`，phase 51d：0x3a08 成功
  （useTime 在 now..now+260）→ 再次请求 status 4 → `0x39e5` 技能行带 use_time →
  DB `plane_skill_cd == [(skill_id, use_time)]` → SIGKILL 重启后 `0x39e4`/`0x39e5`
  仍带同一 use_time 且再请求 status 4；v38→v43 迁移断言检查四张新表/列与默认值。
  总计 **210**。
- arm64 真机：种子 `23202×5` 下点技能按钮 `(994,1640)` / `(994,1786)` 发
  `0x3a08 in=9B -> out=6B`（`pos=2/1 status=0 useTime=...`），DB 落
  `1001|...`、`2002|...`；停 12381 重启 + `m5_launch.sh` 冷启动后 `0x39e4 -> 0x39e5
  out=89B` 读回冷却，冷却期内点按钮客户端不再发 `0x3a08`，到期后再点 `(994,1786)`
  发 `status=0 useTime=1797698010` 并更新 DB。

### 2. B4 尾 3 七个命令

- `include/pkq/world.hpp`：新增 `kCmdKarosRoleDtl 0x39ED/0x39EE`、
  `kCmdKarosReplay 0x39EF/0x39F0`、`kCmdKarosTalk 0x39F6/0x39FB`、
  `kCmdKarosGetTalk 0x39F7/0x39F8`、`kCmdKarosGetRank 0x39F9/0x39FA`、
  `kCmdKarosReborn 0x39FD/0x39FE`、`kCmdKarosSeasonInfo 0x3A04/0x3A05`；
  `kKarosRebornOk=1/kKarosRebornRejected=0/kKarosReplayUnavailable=2`；
  `KarosChatLine{u32 role_id,string name,string text,u8 ext}` 与私有
  `std::deque<KarosChatLine> karos_chat_`（上限 50 行，纯内存）。
- `include/pkq/frame.hpp`：`ResponseCommandFor` 新增 7 个 case（含非相邻
  `0x39F6→0x39FB`）；`src/main.cpp` `--self-test` 加 7 条映射断言；
  `src/world.cpp` `HandleCommand` 派发 7 个 case。
- `OnKarosRoleDtl` 回 4×u16 0；`OnKarosReplay` 回 status 2；`OnKarosTalk` 用
  `in->ReadString`（客户端 `cs_carlos_talk` 用 `SerBuffer::Write(buf,strlen)`，请求体
  是 `u16 长度 + 文本`，不是裸字节；首版按 `in->data()` 导致文本前混入 `00 07` 不显示）
  写入/回显 `PM_Carlos_Talk` 并广播其它会话；`OnKarosGetTalk` 回 `u16 n + n×行`；
  `OnKarosGetRank` 回 `u16 n + n×PM_Carlos_Rank_Dtl`（最多 20 行 + 自己补一行，
  serverID=1，score=min(damage,0xFFFF)，get/kill/type=0）；`OnKarosReborn` 报名 1 否则 0；
  `OnKarosSeasonInfo` 回 `u8 1 + u32` 本季末（`KarosSeasonEndUnix` = 本季末 quarter
  起点次日 0 点）。
- `tools/vertical_slice.py`：常量与 `read_karos_talk_row`/`read_karos_rank_dtl_row`，
  B4 tail 3 一条断言（0x39f6 回显 + 0x39f7 增长 + 0x3a04 区间 + 0x39f9 含自己 +
  0x39ed 8 个零字节 + 0x39ef b"\x02" + 0x39fd b"\x01"）；两个 fresh DB 各 **311**。

### 3. Type-105 拆行 + 全量刷新

- `include/pkq/world.hpp`：`kScItemBag 0x2984`、`kPlaneCopyUidBase 0x100000000ULL`、
  `kPlaneCopyMaxRows 500`、`IsPlaneSplitItem`、`PushBagRefresh`。
- `src/world.cpp`：`PlaneCopyUid(item_id, index)`（index 0 → uid==item_id；i≥1 →
  `0x100000000 | item_id<<16 | i`）与 `ResolvePlaneItemUid`；`WriteItemBag` 对
  Type-105 每份输出 `count=1` 行；`PushItems`/`PushItemCounts` 遇 Type-105 降级为
  `PushBagRefresh`；`OnItemBag` 改用 `PushBagRefresh`；`OnPlaneEquip` /
  `OnPlaneEquipComposeBatch` uid 走 `ResolvePlaneItemUid`；合成成功改
  `PushBagRefresh(session, /*pre_push=*/true)`（单帧 `0x2984`，无 `0x2976`）。
- `tools/vertical_slice.py`：`parse_bag_payload`/`bag_rows`/`bag_items` 按 item_id
  求和；B4 tail 2 新增 `split_rows`、`comp0_refresh` 断言。

### 4. arm64 原 UI 验收（1080×2340，无 Frida 伪造回包/删节点）

- 备份 `data/pkq.db` → `/tmp/pkq_b4tail3_before.db`（v41，md5
  `cc9a6ae6f51159b6aa1988f00aa236cc`）；seed `karos.plane_level=6`、`role.level=40`、
  `item 23202×5`；重启 12381 迁移到 v43；`bash tools/m5_launch.sh` →
  `M5 PASS (error get=0)`。
- 登录帧：`karos info role=1 battles=3 buy=0/3 plane=6`、`0x39d7 out=31B`、`0x3a33
  out=3B`、`karos war role=1 inWar=1`、`0x39df out=219B`、`karos get talk rows=0`、
  `0x39f7 out=2B`、`karos season info end=1798732800`、`0x3a04 out=5B`。
- Type-105：`frida_goto_plane.py --wait 4` → 槽 `(190,1610)` 开
  `PM_LayerPlaneEquipList`：`能量防御盾.Lv2`、`闲置数量：5`、`已装备数量：0`、
  `单次消耗：500.00千`、`最大消耗：500.00千`（拆行后口径正确）；点批量合成
  `(962,2149)` → `[world] plane compose role=1 mode=1 item=23202 groups=1 cost=500000
  status=0`、`0x5b0d in=9B -> out=1B`、只一帧 `pre-push cmd=0x2984 out=1754B`（无
  `0x2976`）；DB `23302|1`、gold `47736974`，面板显示 `能量防御盾.Lv3`。截图
  `artifacts/b4tail3_type105_split_20261219.png` /
  `artifacts/b4tail3_type105_batch_after_20261219.png`。
- 战场：顶页签 `(354,362)` 切卡洛斯，`PM_LayerKarosSign` 显示 `剩余次数:3` /
  `本赛季结束倒计时`（`artifacts/b4tail3_karos_sign_20261220.png`）；点
  `进入战场 (540,1950)` → `karos self role=1 name=vsh11106 level=40 plane=6 skills=3`、
  `0x39e4 in=0B -> out=89B`，`PM_LayerKarosMain` 绘 5 矿点 + 飞机 + 3 技能按钮。
- 聊天：点聊天按钮 `(1045,1899)` 打开 `PM_LayerKarosChat`；点输入框 `(440,2093)` →
  `adb shell input text tail3hi` → `adb shell input keyevent 66` 提交并关闭原生
  EditText（键盘弹出时 `(931,2093)` 被键盘挡住，不可直接点发送）→ 点发送
  `(931,2093)`：日志 `karos talk role=1 len=7 rows=1`、`0x39f6 in=9B -> out=24B`，
  原聊天行显示 `vsh11106：*ai*3hi`（客户端脏词过滤把 t/l 替换成 `*`）。截图
  `artifacts/b4tail3_karos_chat_sent_20261220.png`。
- 战绩：点 `战绩 (295,352)` → `karos get rank role=1 rows=1`、`0x39f9 in=0B ->
  out=29B`，表格显示 `vsh11106 / [1区-1] / 40 / 0 / 0 / 1143`。截图
  `artifacts/b4tail3_karos_rank_20261220.png`。
- 载具详情：回战场点飞机中心 `(202,1331)` 展开菜单 → 点左侧查看 `(88,1330)` →
  `karos role dtl role=1 target=1 server=1`、`0x39ed in=8B -> out=8B`，原
  `PM_LayerKarosPlayerReport` 显示 `vsh11106[1区-1]` / 载具详情 / 载具成员 / 载具技能；
  X `(1013,550)` 关闭。截图 `artifacts/b4tail3_karos_player_report_20261220.png`。
- 未在原 UI 触发：`0x39ef` 仅 `TK_SceneGame::rePlay` 调用（战场层无入口）；
  `0x39fd` 的“立即复活”按钮在 `rebornSec != 0` 时显示，本服 `WriteCarlosPlayerPart`
  写 `rebornSec=0`（常活），故原 UI 不可达；两条均由协议断言覆盖，未伪造/删节点。
- 坐标入 `tools/coords.json`：`karos_sign_panel`、`karos_chat_panel`、
  `karos_player_report`、更新 `karos_war_panel` 与 `plane_equip_panel`。

### 5. 收尾与终态

- 停 12381、删 `data/pkq.db-wal`/`-shm`，从 `/tmp/pkq_b4tail3_before.db` 恢复
  `data/pkq.db` 并重启；日志 `[db] schema at version 43 (was 41)`；pid **21707**，
  日志 `/tmp/pkq_srv.log`。
- 终态：`pragma user_version=43`；role1 `level=1 exp=0 role_rank=1 gold=48236974
  diamond=12780 energy=180`；`karos.day=20261219 sign=1 plane_level=2
  special_display_type=0`；`plane_equip`/`plane_skill_cd` 0 行；Type-105 仅
  23101/23102/23106 各 1；`build/libgame_fix28.so` md5 未变。
- 测试复跑：build / `--self-test` / ctest 1/1 / `vertical_slice` **311 ×2**（两个
  fresh DB）/ `persistence_check` **210** 全绿。


---

## 2026-12-20 M16 切片 6 成长主线任务（schema v44；arm64 原 UI 验收）

### 1. 反编译侦察与命令链

- `PM_SevenGrowManager::onServerMsgRecv` 的 0x4011/0x4013 链：`cs_maintask_info 0x4011`
  空体（`TK_SceneLoading::initDataOnFrame` 每次进场景发；builder 写 u8 0 + u16 cmd，
  期望 0x4012）→ `PM_SevenGrowManager::sc_maintask_info @0x1ccb400` 先清数组再只插
  1 个 `PM_ServerGrowTask {u32 taskID, u64 finish, u8 state}`；`cs_maintask_draw 0x4013
  {u32 taskID}`（`PM_LayerGrowMainTask::onGetClick`）→ `PM_SevenGrowManager::
  sc_maintask_draw @0x1ccbbec` 读 `u8 status`，只有 status==1 继续
  `u16 n + n×p_rewardValue`；状态码 1 成功/2 任务不存在/3 已经领取/4 未完成/5 未开启。
- 明确排除：`0x4015/0x4016`、`0x4017/0x4018` 是 `TK_TutorialManager` 的位图链（已实现
  `role_flag` kind2，教程功能）；`xml/growtask` 371 行 / 7 个 `day` 组属于
  `cs_payGuide_seven_*`（0x3dbf/0x3dc1/0x3dc4/0x3dc5/0x3dc7）7 天链，与本切片无关。
- `xml/maintasks`（`reverse/work/decoded_xb/xml/maintasks`）：331 行 id 1001..1331
  连续，`<maintask id desc funtype funtype1 value bgImg>` + `<reward type="2" typeid
  num/>`（`num` 是数量；20007 金币 ×331、20073 石头 ×331、20072 木材 ×268…）；
  文件尾在 `</maintasks>` 后有杂散 0xef 字节，严格 XML 解析失败，服务端按块扫描。
  `funtype` 分布 306×198 / 303×125 / 804×8，是「前往」按钮 changePageID，不是条件。
- 章节映射：普通关 `funtype1` 的 100040/100060/102660 对应 chapterlist page1 的
  第1/3/100章（`number=N`）；转生后 `funtype1` 102720/103460 对应 chapterlist3
  page4 的 90 行（`number=101..190`，第N章 = `100+N`）。

### 2. 实现

- `catalog.hpp/cpp`：`MainTaskProto` + `main_tasks_` + `FindMainTask`/`main_task_count`；
  按块解析 331 行，reward 映射 `RewardEntry{type=1, value=typeid, count=num}`。
- `world.hpp/cpp`：`kCmdMaintaskInfo 0x4011`/`kScMaintaskInfo 0x4012`/
  `kCmdMaintaskDraw 0x4013`；`EvaluateMainTask` 按 desc 前缀判定（等级、转生、普通章、
  转生后章、上阵只数、首只精灵等级、装备强化/精炼→0、精灵进化/转生→0、战力
  `FightPowerOf`、`funtype==804` 家园建筑经 `funtype1/10` 与 `kHomeBuildLocalType`
  映射 `homeland_builds[1..8]`）；`OnMaintaskInfo` / `OnMaintaskDraw`（1/2/3/4/5 状态，
  成功 `GrantRewards` + `PushItems` + `PushCurrency` + `SaveRole`，并在回复后推一帧
  `0x4012` 带下一行）；`frame.hpp` 显式映射 0x4011→0x4012 / 0x4013→0x4014；
  `main.cpp` `--self-test` 加 2 条。
- `repository.cpp`：`kSchemaVersion 43→44`，`maintask_claim(role_id, task_id, PK)`；
  `LoadMaintaskClaims`/`SaveMaintaskClaims`（只插 dirty 的已领 id，`SaveRole` 同事务）。
- `domain.hpp`：`Role::maintask_claims` + `maintask_claims_dirty`（只存已领 id，
  当前行 = 表里第一个未领行；与 `maintask_flags` 教程位图分开）。

### 3. 测试

- `vertical_slice` 新增 M16 slice 6 段：info0 (1001,1,1)、unknown 2、not_open 5、
  领 1001 回 18B（3 条奖励）、push (1002,1,1)、领 1002、领 1003、push (1004,1,0)、
  info (1004,1,0)、1004 拒绝 4、1001 重领 3、1005 拒绝 5；钱包 +5,500,000 coin，
  20072/20073 各 +1650。总 **312 ×2**（fresh DB A/B/C，全部 `ALL CHECKS PASSED`）。
- `persistence_check`：`SCHEMA_VERSION=44`，phase 53（首行 1001、三连领、DB
  `maintask_claim=[1001,1002,1003]`、SIGKILL 后 `0x4011` 仍 1004 1/2、重领 1001 status 3、
  钱包/背包不变）+ v38→v44 迁移（先 DROP `maintask_claim`，迁移后表存在 0 行），
  总 **212** 全绿。
- build / `--self-test` / ctest 1/1 全绿；`build/libgame_fix28.so` md5 未变
  `91bfbc53519fe128f5caaf21659719cc`。

### 4. arm64 原 UI 验收（无 Frida 伪造/删节点）

- 服务端用当前 build 跑 `data/pkq.db`（v43→v44），临时 `UPDATE role SET level=5 WHERE
  id=1` 让 1001/1002/1003 可领（chapter 1 已有 3★ 记录）；备份
  `/tmp/pkq_p1_pre_ui.db` 在播种前保存。
- AVD 重启后 `bash tools/m5_launch.sh` 冷启动 `M5 PASS (error get=0)`。
- 主城 `任务 (829,466)` 打开原任务面板，默认停在 `主线任务` 页签：日志
  `maintask info role=1 task=1001 finish=1/1 state=1` + `0x4011 in=0B -> out=13B`；
  卡片显示「目标: 训练师等级达到2级 / 进度: 1/1 / 完成 / 500.00千 / 600 / 600」。
  截图 `artifacts/m16_maintask_before_20261220.png`。
- 点 `领取奖励 (541,1750)`：`maintask draw role=1 task=1001 claim rewards=3 coin=500000
  ... items=2 next=1002` + `0x4013 in=4B -> out=18B` + `push cmd=0x4012 out=13B`；
  顶栏金币 `48.23百万→48.73百万`，飘 `获得金币*500000 / 木材*600 / 石头*600`，卡片
  当场换成 1002（4.00百万/400/400）。截图 `artifacts/m16_maintask_claimed_1001_20261220.png`。
- 再点两次：1002 → 顶栏 52.73百万、卡片 1003；1003 → 顶栏 53.73百万、卡片切到
  1004「目标: 上阵2只精灵 / 进度: 1/2」，按钮变 `前往`（无领取按钮，与 state 0 一致）。
  截图 `artifacts/m16_maintask_claimed_1002_20261220.png`、
  `artifacts/m16_maintask_next_1004_20261220.png`。
- DB（播种后验收态）：`user_version=44`、`maintask_claim=[(1,1001),(1,1002),(1,1003)]`、
  `role(1).level=5/gold=53736974`、item 20072 11710 / 20073 1710；`adb logcat` 无
  SIGSEGV/Fatal。坐标写入 `tools/coords.json`：`task_panel.tab_main [298,527]`、
  `task_panel.claim_or_go [541,1750]`。

### 5. 收尾与终态

- 停 12381、删 `data/pkq.db-wal`/`-shm`，从 `/tmp/pkq_p1_pre_ui.db` 恢复 `data/pkq.db`
  并重启；日志 `[db] schema at version 44 (was 43)`；pid **45729**，日志 `/tmp/pkq_srv.log`。
- 终态：`pragma user_version=44`；role1 `level=1/exp=0/role_rank=1/gold=48236974/
  diamond=12780/energy=180`；`maintask_claim` 0 行；`build/libgame_fix28.so` md5 未变。


## 2026-12-20 M23 切片 5：龙穴飞行 / 暂停 / 聊天（schema 仍 v44）

**做了什么**：给龙穴（`PM_LayerDragonMain`）补剩余 4 条帧，并把战场状态改成能驱动原 UI
的模型。

- `cs_carlos_relic_mov 0x3a14`（`u32 targID`）→ `0x3a15 u8 status`：0 成功，2 不可前往；
  成功时 `travel=max(2,ceil(hypot/speed))`，写 `dragon_planes_` 并广播 `0x3a2f`；
- `cs_carlos_relic_mov_stop 0x3a16` → `0x3a17` 空回包，把飞机落到当前插值坐标再发
  0x3a2f（无岛屿行）；
- `cs_carlos_relic_talk 0x3a2b`（`SerBuffer::Write` 的 u16 串）→ `0x3a2e` 单行
  `{u32 roleID, string name, string text, u8 ext}`，内存 ring 50 行并广播给其它在线会话；
- `cs_carlos_relic_get_talk 0x3a2c`（空）→ `0x3a2d` `u16 n + n 行`；
- `0x3a12/0x3a13/0x3a2f` 的飞机行复用 `PM_Carlos_Player` 布局（坐标 ×10）；岛屿坐标由
  `DragonIslandPosX/Y` 统一给：1=(160,700)、2=(420,850)、3=(540,860)、4=(120,520)、
  5=(480,600)、6 大 boss=(320,1020)，出生点 (300,420)；
- 战场结束时间不再钉当天午夜：`DragonWarEnd(now)` 维持滚动 2400 秒窗口，保证
  `endTime - serverTime < 0x961` 在大部分时间都成立（否则 `onGoClick` 不发 0x3a14）；
- 进图自动报名：`OnDragonWarBaseInfo`（0x3a12）在 `sign==0` 时置 1 并 `SaveRole`，因为
  `onStartMatchClick` 收到 status 1 会立刻发 `cs_carlos_relic_self`，显式 0x3a21 仍可清 0；
- 两个空回包崩溃点：0x3a29 回 `u32 targID + 25B island part + u16 0`（31B）避免
  `PM_Dragon_island::updatePart+28` SIGSEGV；0x3a25 回 `u16 0 + u8 0 + u16 0`（5B）避免
  `PM_LayerDragonPlayerReport::setGerArrayAddReport+816` SIGSEGV；
- `frame.hpp` + `main.cpp --self-test` 补四条 `ResponseCommandFor` 映射：`0x3a14→0x3a15`、
  `0x3a16→0x3a17`、`0x3a2b→0x3a2e`、`0x3a2c→0x3a2d`。

**为什么这样**：客户端原层 `PM_LayerDragonMain::onServerMsgRecv` 对 0x3a15 只把非 0 当
「不可前往」；0x3a17 的 manager 处理是空实现，所以 0x3a16 的状态变化只能随 0x3a2f 推送；
0x3a2e 的 `PM_Carlos_Talk` 行布局就是 `u32 roleID/string name/string text/u8 ext`。原 UI 的
`PM_NodeDragonAirCraft::onGoClick` 和倒计时都看 `endTime-serverTime < 0x961`，所以旧的
当天结束时间会让大部分白天无法起飞。空回包崩溃来自真机 `adb logcat`：`0x3a25` 触发
`Fatal signal 11`（`setGerArrayAddReport+816`），`0x3a29` 触发 `updatePart+28`。

**验证**：

- `cmake --build build -j8`、`./build/pkq-server --self-test`、`ctest --test-dir build`（1/1）；
- `tools/vertical_slice.py` 两个 fresh DB：**317 PASS ×2 / 0 FAIL**（28j'' 解析角色详情
  四元组 + 岛屿详情 31B，move/arrive/广播/窗口/坐标/聊天断言）；
- `tools/persistence_check.py`：**212 PASS / ALL CHECKS PASSED**（`SCHEMA_VERSION=44` 未变，
  无新表/新列；phase 39/40 与 phase 53 全绿）；
- arm64 原 UI（新二进制，无 Frida 伪造/删节点）：进图日志 `dragon enter auto-sign role=1`
  + `pre-push 0x3a12 out=253B`；双击岛5 `(810,1195)` 起飞（`0x3a14 in=4B -> out=1B`、
  `push 0x3a2f out=101B`），到达 `0x3a29 in=4B -> out=31B` 打开快龙战斗层无崩溃；返回
  `(990,250)` 后重飞，点飞机弹 `查看/暂停`，点暂停发 `0x3a16`（`dragon move stop role=1
  at=(382,808)`），飞机停住且 1.2 秒不再移动、不触发到达；聊天输入 `hello` + keyevent 66 +
  发送 `(931,2093)` → `0x3a2b in=7B -> out=22B`，行显示；全程无 `Fatal signal/SIGSEGV`。
- 截图 `artifacts/m23_dragon_map_20261220.png`、`m23_dragon_island_detail_20261220.png`、
  `m23_dragon_stop_popup_20261220.png`、`m23_dragon_stopped_20261220.png`、
  `m23_dragon_chat_sent_20261220.png`；坐标入 `tools/coords.json` 的 `dragon_map` /
  `dragon_chat`。
- 验收后停 12381、删 WAL/SHM，从 `/tmp/pkq_p2_pre_ui.db`（md5
  `b8987fbb482fe3db16c6db3c5a2f4202`）恢复并重启，pid 88274，schema v44，
  `libgame_fix28.so` md5 `91bfbc53519fe128f5caaf21659719cc` 未变。


## 2026-12-20 P3a M27 legacy 旧版扭蛋 4 命令（schema 仍 v44）

**做了什么**：把 `TK_ShopBoxTemplete` 同族最后 4 条旧命令从生成桩换成真实 handler，
协议级 + 持久化覆盖，不改 schema。

- `cs_box_shop_view 0x2EF6 {u32 boxId, u8 mode} -> 0x2EF7`：`u8 status`，1 时
  `u16 count + count × {u8 type, u32 value}`（只读，不改状态）；
- `cs_box_shop_refresh 0x2EF8 -> 0x2EF9`：同 rows 后追加 `u32 refreshTime =
  LocalDayEnd(now)`，该层 slot counter +1 并 `SaveRole`；
- `cs_box_shop_get 0x2EFA -> 0x2EFB`：仅 `u8 status`；按当前 counter 生成 offer，
  物品模式扣 1/10 个该层货币道具，钻石模式扣 400/4000（并记 `kDailySpendDiamond`），
  `ApplyBoxRewards` 发奖、counter +1、`SaveRole`；资源不足/非法回 3 且不改状态；
- `cs_box_free_get 0x2EFC {u8 freeId} -> 0x2EFD`：仅 `u8 status`；freeId 1/11→layer0、
  2/12→layer1、100/110→layer2；用钻石免费计数 keys 9/11/13 + 上限 1，已用回 2，
  否则发放 layer/mode=1 当前 slot1 offer 并同时推进 slot counter 与免费计数；
- 模式语义：0 物品单抽、1 钻石单抽、2 钻石十连、3/4 物品十连（slot 0 兼容）；
  boxId 经 `BoxLayerOf` 接受 24001/24002/24003/24100；offer 计数复用 `role_daily`
  keys 17..25（`17 + layer*3 + slot`），确定性 seed 复用 `MakeBoxReward`，保证
  view/refresh 与 get/free_get 发奖一致；pre-push 顺序同 `OnBoxShop`；
- `frame.hpp` + `main.cpp --self-test`：4 条显式 `ResponseCommandFor` + 4 条断言。

**为什么这样**：当前客户端主城扭蛋走 `PM_LayerNewEgg`（已实现链），老
`PM_LayerCardBoxShop::create`（0x13e1a78）与 `PM_LayerCallShopNewMain::create`
（0x13c65b0）均无调用者，原 UI 不可达；按约束不删节点、不做 Frida 伪造，用协议断言
+ 持久化断言覆盖，并把死 UI 证据写进 `M27_GACHA.md` §7.2。

**验证**：

- `cmake --build build -j8`、`./build/pkq-server --self-test`（all passed）、
  `ctest --test-dir build`（1/1）；
- `tools/vertical_slice.py` 两个 fresh DB：**323 PASS ×2 / 0 FAIL**（M27 第 32 节
  新增 6 条 legacy 断言）；
- `tools/persistence_check.py`：**213 PASS / ALL CHECKS PASSED**（`SCHEMA_VERSION=44`
  不变；phase 54 断言 role_daily keys 17/21/11 = 2/1/1、SIGKILL 后 view2/背包/ger
  保持、再次 free_get(2)=2）；
- 设备服 12381 未触碰，db/role1/libgame_fix28.so md5 保持终态；无 arm64 原 UI 验收
  （死 UI，原因见规格 §7.2）。


## 2026-12-20 M15 新签到切片 4：老虎机/抽奖池/筹码兑换（schema v45）

**做了什么**：补齐 `xml/sign_lottery` 驱动的奖池抽奖、老虎机与筹码兑换，回填
`0x4206 info` 的 4 个槽位，新增 `dsign_lottery` 表。

- `cs_dSign_draw 0x4212 -> 0x4213`：每日 1 次，按当前 `pool_lv` 的
  `xml/sign_lottery` 奖励用确定性 `mt19937_64` 抽 1 行；成功回
  `u8 status(1) + u8 rewardIndex(1-based) + u16 poolLv + u16 1 +
  p_rewardValue + u16 leftDraw + u16 poolLvUpLeft`；每抽 3 次升 1 级（最多 6 级）；
  重复/无次数回 1 字节 status 2；
- `cs_dSign_laohuji 0x4214 -> 0x4215`：`{u32 bet}`；`bet=0`/`>max=1000`/
  `>chips` 回 2；3 个 1..7 图案，三连同号 `payout=bet*r1`，否则 0；
  回 `u8 1 + u16 3 + 3×u8 + u32 ratio×100 + u32 payout`，钱包
  `chips -= bet; chips += payout`；
- `cs_dSign_convert_chip 0x4216 -> 0x4217`：`{u8 type, u32 amount}`；
  type1 钻→筹码 `floor(amount*dtoc=0.1)`、type2 筹码→钻
  `floor(amount*ctod=9)`；回 `u8 1 + u32 chipDelta(负数为补码) +
  u8 reserved(type) + u32 diamondDelta`，type1/2 均 `PushCurrency`；
- `Role` 新增 `dsign_chips/dsign_pool_lv/dsign_pool_draws/dsign_lottery_day/
  dsign_pool_left/dsign_lottery_dirty`；`dsign_lottery(role_id PRIMARY KEY,
  chips, pool_lv, pool_draws, draw_day, pool_left)` v44→v45；
  `OnDSignInfo` 回填 `LeftDrawCount/PoolLv/PoolLvUpLeftTimes/ChipNum`，
  `OnDSignSign`/`OnDSignReSign` 的 chips 槽改为 `role->dsign_chips`；
- `ResponseCommandFor` 3 条显式映射（0x4212→0x4213、0x4214→0x4215、
  0x4216→0x4217）+ `--self-test` 3 条；
- 可达性：`PM_LayerDailyRewardPool` 无 `create()` 调用者（死 UI），0x4212 只做
  协议级断言；不做 Frida 伪造；老虎机/兑换本轮未跑 arm64 原 UI。

**验证**：

- `cmake --build build -j8`、`./build/pkq-server --self-test`（all passed）、
  `ctest --test-dir build`（1/1）；
- `tools/vertical_slice.py` 两个 fresh DB：**330 PASS ×2 / 0 FAIL**（M15 步骤 21d
  新增 7 条）；
- `tools/persistence_check.py`：**218 PASS / ALL CHECKS PASSED**（`SCHEMA_VERSION=45`；
  phase 55 断言 `dsign_lottery` 行、抽奖/兑换/老虎机、SIGKILL 保持；v38→v45 迁移含
  `dsign_lottery`）；
- 设备服 12381 未触碰，db/role1/libgame_fix28.so md5 保持终态。


---

## 2026-12-20 M27 切片 8 传奇扭蛋 / 点券商城（schema v46）

**目标**：把 P0 第 2 项 802 传奇扭蛋/点券商城从 STUB 改为真实 handler
（`cs_box_ticket_info 0x2F00`、`cs_box_ticket_shop 0x2EFE`）。

**反编译结论**：

- `PM_TicketInterface::cs_box_ticket_shop @0x1d08690` 用一个 `WriteUINT8` 写 mode，
  虽 `protocol.yaml` 原记 `['int']`，真实请求体只有 1 字节；yaml 已同步为
  `['unsigned char']`。
- `PM_TicketInterface::onLoadingScene` 发 `cs_box_ticket_info`；`sc_box_ticket_info
  @0x1d08cac` 存两个 `u16` 价格到 `+0x30/+0x32`，`PM_LayerTicketMain::onResetWnd`
  按 “X %d” 打印；`sc_box_ticket_shop @0x1d08760` 行类型 1..5 是货币、6 道具、
  7 精灵（`type_id<<16 | count`）。
- `TH_RoleData/TK_RoleData::sc_role_update_ticket @0x1f3b938` 写 `+0x19c`，客户端
  `onServerMsgRecv` 处理 0x27b3、0x2efe/0x2f00 回包。`PM_TicketInterface` 的
  `getFunctionType()` 为 `0x322`（802），`PM_LayerTicketMain` / `PM_NodeNewEgg`
  有 create 链；本轮未跑 arm64 原 UI 验收。

**实现**：

- `catalog` 解析 `xml/item/showGer`（57 个 `<Ger>`，去重 33 个 `gertypeid`，
  全部命中 `xml/general`），暴露 `ticket_spirits()`，日志
  `[catalog] 33 ticket-shop spirits (xml/item/showGer)`。
- `Role` 新增 `ticket`（点券，默认 0）；schema v45→v46 `ALTER TABLE role ADD COLUMN
  ticket INTEGER NOT NULL DEFAULT 0`，`LoadRoleByAccount`/`LoadRoleById` 读回，
  `SaveRole` 绑定 `?19`；`sc_role_info` 字段 53 回填 `role.ticket`。
- `ResponseCommandFor` 显式映射 `0x2F00→0x2F01`、`0x2EFE→0x2EFF`；`world.hpp`
  加 `kCmdBoxTicketInfo 0x2F00` / `kCmdBoxTicketShop 0x2EFE` /
  `kScBoxTicketInfo 0x2F01` / `kScBoxTicketShop 0x2EFF` /
  `kScRoleUpdateTicket 0x27B3` / `kTicketCostOne 280` / `kTicketCostTen 2800`。
- `OnBoxTicketInfo` 回 `u16 280 + u16 2800`；`OnBoxTicketShop` mode 1/2 扣
  280/2800，余额/参数/奖池不满足回 `u8 2`；确定性 `mt19937_64` 从 33 只精灵均匀
  抽取，生成 Ger、`SaveRole`，`pre_push` 0x27B3（余额）与 0x28EA（新精灵），
  回 `u8 1 + u16 count + count×{u8 7, u32 type_id<<16|1}`；日志
  `[world] box ticket shop ...`。客户端没有价目/奖池表，280/2800 与均匀池是
  服务端自建模型（`M27_GACHA.md` §8）。

**验证**：

- `cmake --build build -j2`、`./build/pkq-server --self-test`（all passed）、
  `ctest --test-dir build`（1/1）；
- `tools/vertical_slice.py` 两个 fresh DB：**331 PASS ×2 / 0 FAIL**（M27 slice 8
  新增价格、空钱包拒绝、非法 mode、单抽、十连与推送断言）；
- `tools/persistence_check.py`：**220 PASS / ALL CHECKS PASSED**（`SCHEMA_VERSION=46`；
  phase 56 单抽/十连/余额/精灵顺序/SIGKILL、v36/v37/v38 旧库迁移补 `ticket` 列检查）；
- 设备服 12381 未触碰，db/role1/libgame_fix28.so md5 保持终态。

---

## 2026-12-20 旧签到 113 / 登陆礼包（PM_DailyRewardDataManager，schema v47）

**目标**：把 P0 第 1 项 113 旧签到（`0x50DD/0x50E0`）从 STUB 改成真实 handler，
与 818 新签到分开建表，奖励共用 `xml/sign`。

**反编译结论**：

- `cs_sign_reward_info @0x133dAA4` 空体，由 `TK_SceneLoading::initDataOnFrame`
  登录必发；`sc_sign_reward_info @0x133dB64` 读 `u8 status`，status=1 时读两段
  `u16 count + count×PM_SingleSignReward`（行=`u8 signCount,u16 n,n×p_rewardValue,
  u8 isGet`），最后 `u8 sumSignCount + u8 isGetSignReward`。
- `cs_sign_reward @0x133d2C8` 为 `{u8 type, u8 signCount}`；`sc_sign_reward
  @0x133d3B0` 先读 `u8 status, u8 type, u8 signCount`，status=1 时再读 `u16 n +
  n×p_rewardValue`，并按 signCount 置 isGet 弹窗。
- `PM_DailyRewardMainLayer::tableCellAtIndex @0x13455B0` 只允许
  `signCount == sumSignCount+1` 且 `isGetSignReward==0` 的格发 type1；`onResetWnd
  @0x134BBdc` 进度在当月<30 天按 `sumSignCount<<2`（分母25），≥30 天按
  `sumSignCount*100/30`（分母30），故累计档位为 5/10/15/20/25，30 天月加 30；
  `OnMenuClick1..11` 读 `sumSignArray[0..]`，未领且 `signCount <= sumSignCount`
  才提交 type2。

**实现**：

- `Role` 新增 `legacy_sign_month/days/last_day/sums/dirty`；`EnsureLegacySignMonth`
  在本地月变化时重置并标 dirty。
- 新表 v46→v47：`legacy_sign(role_id, month, signed_days, last_day, PK(role_id,
  month))`、`legacy_sign_sum(role_id, month, threshold, PK(role_id,month,threshold))`；
  `LoadLegacySign`/`SaveLegacySign` 接入 `LoadRoleByAccount`/`LoadRoleById` 与
  `SaveRole` 事务；`kSchemaVersion=47`。
- `world.hpp` 加 `kCmdSignRewardInfo 0x50DD` / `kCmdSignReward 0x50E0`；
  `ResponseCommandFor` 显式 2 条（0x50DD→0x50DE、0x50E0→0x50E1）+ `--self-test` 2 条。
- `OnSignRewardInfo` 发 status=1、当月天数个月签行（1..N，isGet=day<=signed）、
  累计档位行、`sumSignCount`、`isGetSignReward`；`OnSignReward` type1 要求
  `last_day != today` 且 `signCount == signed_days+1` 且 ≤当月天数，type2 要求合法
  档位/未领/`signed_days >= threshold`；发奖走 `GrantRewards`/`WriteRewardValue`，
  `PushItems` + `SaveRole`，成功回 `1,type,signCount,u16 n,rows`，拒绝回 3 字节
  `2,type,signCount`。

**验证**：

- `cmake --build build -j2`、`./build/pkq-server --self-test`（all passed）、
  `ctest --test-dir build`（1/1）；
- `tools/vertical_slice.py` 两个 fresh DB：**332 PASS ×2 / 0 FAIL**（旧签到新增
  月签/累计列表形状、day1 发奖、重复/跳签/同日再签/未达档位/非法档位/非法 type 断言）；
- `tools/persistence_check.py`：**223 PASS / ALL CHECKS PASSED**（`SCHEMA_VERSION=47`；
  phase 57 断言 day1 写 `legacy_sign(202612,1,today)`、种 signed_days=5 后 type2
  发徽章 200000 并写 `legacy_sign_sum(5)`、SIGKILL 保持；v38→v47 迁移额外 DROP
  两新表后断言重建为空）；
- 113 原 UI 待 arm64 真机验收（`M15_LEGACY_SIGN.md` §5）；设备服 12381 未触碰，
  db/role1/libgame_fix28.so md5 保持终态。

---

## 2026-12-20 109 商店补齐（TK_ShopManager + PM_ChargeInterface，schema v48）

**目标**：把 `TK_ShopManager` 剩余 7 条（实际 8 条含 `PM_ChargeInterface 0x2EBC`）
从零值桩换成真实 handler，并让合成商店与商店专用货币完整落库。

**反编译结论**：

- `cs_shop_encounter 0x29d6` 空体；`sc_shop_encounter` 读 `u16 count`，每行
  `u16 shopId + u32 refreshsec + u16 goodsCount + goodsCount×u16 goodsId`，末尾
  再读 `u32`；50000 分支 cast `TK_MysterShopInfo`，末尾 u32 是
  `PM_UnionShop::onFreshClick` 的 `getUnionCoinRefresh` 门槛。
- `cs_shop_refresh 0x29e0` 写 `{u8 0,u16 0x29e0,u16 shopId}`，预期 0x29e1；
  `sc_shop_refresh`：`u8 status`，=1 时 `u16 count + 每行 u16 shopId,u32 refreshsec,
  u16 goodsCount + goodsIds`；6666/50000 是客户端 `initShopData` 合成的商店。
- `cs_shop_seed 0x29e7` 读 6676 商品表，`sc_shop_seed`：`u16 count` + 每行
  `u16,u32×3`；`cs_shop_set_pay_type 0x29ec` 请求
  `[u32,u32,std::vector<u32>]`，协议无 response_fields；`cs_shop_family_limit_info
  0x29e2` 空 → `u8+u16` 后 `PM_UnionShopInfo::read`（u8/u8/u16/u16/u16 +
  `TK_RewardData`），`cs_shop_family_lilmit_buy 0x29e4` 读 1 字节；`cs_role_newLimit_all
  0x2657` 空 → 0x2658 `u16 + 3×u16` 行；`cs_activity_get_payExt_info 0x2ebc` 的预期
  应答号硬编码在 `PM_ChargeInterface+0x20 = 0x2793`，不是 +1。
- `xml/shop/goods` 1336 行无重复；未归属表商店 874 行中 37 行 MT2/3 归 6666，
  725 行 MT6 归 50000。`PM_UnionShopInfo::read`/`sc_shop_family_lilmit_buy` 的
  `useTimes` 在客户端 row+0x1c，需服务端持久化。

**实现**：

- `include/pkq/catalog.hpp` / `src/catalog.cpp`：新增 `kShopMysteryId 0x1a0a`、
  `kShopUnionCoinId 50000`、`kShopSeedId 0x1a14`；解析 shop.xml 后把未归属
  goods 按 MT2/3→6666、MT6→50000 补 `shop_id`；新增 `ShopGoodsOfShop(shop_id)`。
- `include/pkq/domain.hpp` / `src/repository.cpp`：`Role` 新增 `union_coin/resolve_coin/
  honor/fly_stone/practiceland_point`、`shop_refresh_sec/family_limit_uses` 及
  dirty；`kSchemaVersion=48`，v47→v48 条件 `ALTER TABLE role`（五列）+ 新表
  `shop_refresh`、`shop_limit_use`；两个 SELECT 追加五列，`SaveRole` 同事务
  `SaveShopState`；加 `LoadShopPurchases`→`LoadShopState`。
- `include/pkq/world.hpp` / `src/world.cpp`：新增 8 组命令常量与 handler；`ResponseCommandFor`
  加 `0x2EBC→0x2793`；`PushWalletCurrency` 按货币推
  `0x2778/0x27D8/0x27CB/0x27B4/0x27C0`；`OnShopBuy` 支持 6666/50000 与 5 个新钱包
  （徽章不足回 4/声望不足，其余回 6）；`WriteRoleSnapshot` 字段 43/45/46/54/58 回填。
- `tools/vertical_slice.py`：新增 11 条 step（到 **343 ×2**），协议级覆盖上述 8 条
  的请求/应答线形与推送；`tools/persistence_check.py`：`SCHEMA_VERSION=48`，phase 58
  两条断言（**225 PASS**）覆盖钱包注入/SIGKILL、公会限购计数、50000 刷新计时与
  v38→v48 迁移。
- 规格：`M28_SHOP_FULL.md`；文档同步 `M7_PERSISTENCE.md` / `HANDOFF_NEXT.md` /
  `ARM64_CHECKLIST.md` / `PLAN_B.md`。

**验证**：

- `cmake --build build -j8`、`./build/pkq-server --self-test`（all passed）、
  `ctest --test-dir build`（1/1）；
- `tools/vertical_slice.py` 两个 fresh DB：**343 PASS ×2 / 0 FAIL**；
- `tools/persistence_check.py`：**225 PASS / ALL CHECKS PASSED**；
- 设备服 12381 未触碰，db/role1/libgame_fix28.so md5 保持终态；109 原 UI 待 arm64 验收。

下一步：`/tmp/pkq_inventory.md` §2 P0：**115 分解炉**（5 条）→ **103 合成炉**（8 条）→
**404 膜拜钻石兽** → **110 联系GM** → **804/716/713 home 剩余 7** → **114 成就**。


---

## 2026-12-20 115 分解炉（ItemManager 五条命令，schema 仍 v48）

**结论**：`ItemManager` 五条 STUB 全改为真实 handler，`vertical_slice` **350 ×2**、
`persistence_check` **229**（phase 59）全绿，schema 不变；115 原 UI 待 arm64 验收。

### 1. 反编译与协议

- `protocol.md` / `protocol.yaml`：`0x2994 cs {u16 n, n×(u8 kind, u64 uid)} ->
  0x2995 sc {u8 status, u64 decomposeID, u16 n, n×rewardRow}`；
  `0x2997` 空 -> `0x2998 {u8, u16 n, rows}`；`0x2999 {u64 decomposeID} ->
  0x299A {u8, u64 newID, u16 n, rows}`；`0x299B -> 0x299C {u8, u32}`；
  `0x299D -> 0x299E {u8, u16 1, rewardRow(type6, 20036|1)}`。
- `PM_LayerHomelandCompose::sendResolve` 写 `0x2994`；`onMultiBuyClick` 依
  `+0x244` 分流。`ItemManager+0xc0`=decomposeID、`+0xc8`=resolveCost、
  `+0x410`=选中列表、`+0x420`=奖励列表、`+0xcc`=6×7 格、`+0x1d0` 槽对象；
  `TK_LayerRewardMore::onResolveAgainClicked` 读 `+0x420/+0x270` 发 `0x2999`。
  `sc_item_decompose` 清 `+0x410`，u8 flag 后 u64 ID 再 u16 奖励行；
  `ItemManager::sc_item_bag` 调 `updateResolveCoin(getResolveCoin(), true)`，
  奥义结晶是 UID 1 / item 20037 的伪背包项。
  `PM_LayerResolveMain::onResetWnd` 用钻石（`getGold+getGoldBoune`）与
  `getResolveCost` 比较，因此 `0x2997` 扣 **钻石**（取 30，对应还原药剂商店价 30 钻）。

### 2. 实现

- `include/pkq/catalog.hpp` / `src/catalog.cpp`：`EquipDecomposeExp(kind,star)`、
  `DecomposeGrade`、`FindDecomposeBook`；解析 `xml/item/equip_decompose`
  （ger/gerEquip/gerStone/trainerEquip）、`xml/item/equip_dec_grade`（0/10/100/1000/5000）、
  `xml/decompose_book`（158 行，`11001..13076` → `20132 修行积分 ×800|15000`）。
- `include/pkq/world.hpp` / `src/world.cpp`：新增 5 命令常量与 `PendingDecompose`
  （进程内 map，重启失效）；`OnItemDecompose` 校验种类/上限 10/精灵不重复/背包数量/
  特性书表项，再原子消耗、生成并应用奖励、`SaveRole`、推送移除精灵/背包刷新/
  `PushCurrency`/`PushWalletCurrency(0x27D8)`；`OnItemDecomposeAgain` 消耗 1 还原药剂
  替换奖励并递增 ID（缺药 5）；`OnItemDecomposeByMoney` 扣 30 钻石替换奖励保留原 ID；
  两个 `*_cost` 回固定行；`CanReplaceDecomposeRewards`/`RemoveDecomposeRewards` 防
  花掉奖励后重 roll 套利；`RewardRow` type3 徽章 / type6 `(item|count)`。
- `src/main.cpp --self-test` 增 5 条相邻映射断言（默认 +1 规则已覆盖）。
- 无 schema 变更（仍 v48）：pending 不落库是本命令的有意设计，奖励/消耗已由现有
  `SaveRole` 原子落库。

### 3. 断言与测试

- `tools/vertical_slice.py` 新增 7 条：成本回复、三类非法请求不改角色、四类输入
  分解与 0x27D8 推送/精灵删除/入包、0x2999 耗药替换+旧 ID 拒绝、0x2997 扣 30 钻石
  且不耗药、kind5 特性书 `11001→20132×800` 钱包不变；总计 **350 PASS ×2**。
- `tools/persistence_check.py`：`SCHEMA_VERSION=48` 不变；phase 59（4 条）验证
  全链路落库、SIGKILL 重启后背包/钱包/库保持、旧 pending ID/by_money 返回 2；
  完整运行 **229 PASS**。
- `cmake --build build -j8`、`--self-test`、`ctest`（1/1）全绿。

### 4. 待办

- B7 规则：115 分解炉原 UI（arm64）验收待补；设备服 12381 与
  `build/libgame_fix28.so` 未触碰。下一步按 P0 顺序：**103 合成炉**（8 条）→
  **404 膜拜钻石兽** → **110 联系GM** → **804/716/713 home 剩余 7** → **114 成就**。

## 2026-12-20 ★ 103 合成炉（PM_ComposeInterface / PM_ComposeMgr，schema 仍 v48）

### 结论

- 九条命令全部由 STUB 改为真实 handler（均 +1，`--self-test` 9 条映射断言）：
  `cs_combine_do 0x3391→0x3392`、`cs_combine_info 0x3397→0x3398`、
  `cs_combine_mega_info 0x3399→0x339A`、`cs_combine_do_mega 0x339C→0x339D`、
  `cs_combine_decompose_birds 0x339E→0x339F`、`cs_combine_evolution 0x33A0→0x33A1`、
  `cs_ger_mirror_info 0x28EF→0x28F0`、`cs_ger_mirror_convert 0x28F1→0x28F2`、
  `cs_ger_mirror_commit 0x28F3→0x28F4`。
- `cs_combine_do` 请求 `{u8 kind, u16 param2, u8 param3, u16 count, count×u64}`，
  应答 `u8 code`（0 成功；1 BadRequest/2 NoCoin/3 NoDiamond/4 BadTarget/5 NoGer/
  6 Unsupported/7 ItemShort），结果走带外推送 `0x3393`（`u16 count` + 行
  `{u16 typeID,u16 level,u8 star}` + `u16 0`）与 `0x3394`（`u16 count` + 行
  `{u16 itemID,u32 number,u16 0,u8 star}` + `u16 0`）。
- kind：1 模板配方（`xml/item/combine` 115 行，type1 精灵/type2 物品）；2/3 命中配方
  表走配方否则随机；4 批量随机 5 个一组；5 升星石三件同族 10M/50M；6 训练师 Z 装备
  `param2=aim_id`（`zequip_trainer_compose` 96 行）；7 阵型装备升级 `uids[0]` 反查
  配方；8 超精灵合成（`alphager_compose` 8 行）；9 远古涅槃（4×47150 按
  `compose_ger_need_levels={0,100,200,300}` 门槛 + 100×22056 → 38060）。
- 镜像：成本 500/1000/2000 钻石（星 5/6/7），`PendingMirror` 仅进程内；`0x28F3`
  choice 1 提交扣钻替换 type/star，choice 2 放弃，无 pending 且非 2 返回 3。
- 随机类别物品池改为与客户端 `ItemManager`/`NSGameHelper` 一致：1 精灵（排除 2..9
  经验卡）；2 全装备类型除 61/62 与 108..111；3 类型 47..55；4 61|62；5 101..104；
  6 112..114；7 108..111。
- `xml/supergeneral` 单独 `super_gers_` 表，`FindAnyGer` 兼容普通+超精灵；
  `Repository::SaveGers` UPDATE 补写 `type_id`（mega/mirror 原地改 type_id 必须落库）。
- 无 schema 变更（仍 v48）：钱包/背包/精灵复用 `SaveRole`，镜像 pending 不落库。

### 实现

- `include/pkq/catalog.hpp` / `src/catalog.cpp`：`TrainerZEquipComposeProto`、
  `CombineRecipeProto`、`CombineMegaProto`、`RandomCombineCostProto`、`MirrorRangeProto`、
  `AlphaGerComposeProto` 与加载；`ItemInRandomCategory` / `RandomCombineItemCandidates`
  / `RandomCombineGerCandidates`；commonconfig 合成键（`compose_target_typeid=38060`、
  `compose_use_item_typeid=22056`、`compose_use_item_num=100`、
  `compose_ger_need_level1..3=100/200/300`）。启动日志 `compose: 115 recipes, 39 random
  costs, 20 megas, 3 mirror ranges, 8 alpha recipes, 44 supergeneral rows`。
- `include/pkq/world.hpp` / `src/world.cpp`：命令/失败码/pending 结构；`CombinePlan`
  规划器（先全量校验再原子扣费/扣物/改精灵，批量随机禁止本批自喂）；`OnCombineDo`
  九种 kind、`OnCombineInfo`、`OnCombineMegaInfo`、`OnCombineDoMega`、
  `OnCombineDecomposeBirds`、`OnCombineEvolution`、`OnGerMirrorInfo/Convert/Commit`；
  `PushCombineGers/PushCombineEquips`；`SaveGers` UPDATE 加 `type_id`。
- 断言：`tools/vertical_slice.py` 新增 18 条（fresh role `account+"c103"`）覆盖
  info/mega info、失败路径不改状态、kind 1..9 成功与拒绝、mega 5020→7190、birds
  47150/38060、mirror info/convert/commit/abandon/异常；总计 **368 PASS ×2**。
  `tools/persistence_check.py` `SCHEMA_VERSION=48` 不变，phase 60（3 条）验证
  kind9/birds/kind7/mega/mirror 落库与 SIGKILL 重启后保持、pending 失效；总计
  **232 PASS**。build / `--self-test` / ctest 1/1 全绿。

### 待办

- B7：103 合成炉 arm64 原 UI 验收待补；设备服 12381 与 `build/libgame_fix28.so`
  未触碰。下一步按 P0：**404 膜拜钻石兽**（0x343e/0x3443）→ **110 联系GM**
  （0x2796/0x2794）→ **804/716/713 home 剩余 7** → **114 成就**。

## 2026-12-20 ★ 404 膜拜钻石兽（TK_LayerUnionOrz / TK_UnionManager，schema v49）

### 结论

- 新增/补全 4 条成对命令：`cs_family_worship 0x343A→0x343B`（请求 `u8 type`；应答
  `u8 reqType, u8 result`，成功追加 `u32 taskId`）、`cs_family_worship_fight
  0x343C→0x343D`（成功 `u8 status, u16 0, WriteStructDatas, u32 reward`，拒绝 3/4
  单字节）、`cs_family_worship_info 0x343E→0x343F`、`cs_family_worship_limit
  0x3443→0x3444`；`ResponseCommandFor` 加 4 条、`--self-test` 4 条映射断言。
- 推送 `0x3440 sc_family_worship_self`（个人次数）、`0x3441
  sc_family_worship_refresh_fight_reward`（战斗奖励）、`0x3442
  sc_family_worship_family`（公会次数+奖池）与 `0x4E8C` 任务变化。

### 实现

- `include/pkq/domain.hpp` / `src/repository.cpp`：`Role` 加
  `worship_task_id/worship_seq/worship_task_fought/worship_fight_reward`，`Guild` 加
  `worship_day/worship_times/worship_reward`；`kSchemaVersion=49`，v48→v49 条件
  `ALTER TABLE` 加 7 列，role/guild 的 SELECT 与 `SaveRole`/`SaveGuild` 全量读写。
- `include/pkq/world.hpp` / `src/world.cpp`：膜拜上限个人 3 / 公会 10 / 奖池每次 +5 /
  刷新 1000 金币；`type1` 按 `xml/task` type 6 顺序挑选当日未领且满足条件的任务，
  `type2` 用同一选择器刷新；`EvaluateTask` 支持条件 125（`role_daily` key 26）与
  800/801/802/803（801 精灵、802 0 阶 Type 50..55 装备进度与领取消耗）；`OnTaskGetInfo`
  type-6 只列当前激活任务；`0x4E89` 领取 64001 时按 `worship_fight_reward` 发钻石并扣
  公会奖池；`OnFamilyWorshipFight` 对 7020 钻石兽跑 `ResolveBattle`，`reward =
  min(池, max(1, 伤害/100))`，战斗只记奖励不发放。
- `tools/vertical_slice.py` 新增 10 条（fresh role `account+"w404"`：无公会拒绝、建会、
  limit/info、无金币刷新拒绝、首次膜拜 61001、3 次上限、刷新 61004..61008、801 收集
  62001..62004、802 收集 63001..63004、64001 挑战/领奖扣池/末次刷新），总计
  **378 PASS ×2**。
- `tools/persistence_check.py`：`SCHEMA_VERSION=49`；phase 61 三条断言（首次膜拜、
  64001 奖励/领取扣池、跨天重置）跨 SIGKILL；v36/v37/v38 fixture 均 DROP 7 列再升
  v49；总计 **235 PASS**。`protocol.yaml` 补 `cs_family_worship` / `cs_family_worship_fight`。
- 规格：`M31_WORSHIP.md`；文档同步 `M7_PERSISTENCE.md` / `HANDOFF_NEXT.md` /
  `ARM64_CHECKLIST.md` / `PLAN_B.md`。

### 待办

- B7：404 原 UI 验收待补（`TK_NodeUnionOrz`/`TK_LayerUnionOrz`、`gui_union_orz.ccbi`；
  `xml/functions` 404 `level=1`，此前“公会 30 级门槛”是误记）；设备服 12381 与
  `build/libgame_fix28.so` 未触碰。下一步按 P0：**110 联系GM**（`0x2796/0x2794`）→
  **804/716/713 home 剩余 7** → **114 成就**。

## 2026-12-20 ★ 110 联系GM（PM_FeedBackInterface，schema v50）

### 结论

- `cs_role_suggest_open 0x2794`（空）→ `0x2795 {u8 open}`，本服固定下发 `1`；
  `cs_role_suggest 0x2796`（`{string title, string content}`，两个 u16 长度前缀串）→
  `0x2797 {u8 status}`（`0` 受理 / `1` 拒绝）。两对均相邻 +1，`--self-test` 补 2 条。
- 拒绝条件：无绑定角色、缺任一字符串/截断、标题或正文为空、同角色距上次受理
  不足 600 秒、SQLite 写入失败。

### 实现

- `include/pkq/world.hpp` / `src/world.cpp`：新增常量与 `OnRoleSuggestOpen` /
  `OnRoleSuggest`；`OnRoleSuggestOpen` 回复 1（客户端 `sc_role_suggest_open` 写入
  `+0x21` 供 `allowShow()`/`getIsOpen()`）；`OnRoleSuggest` 读两串、查
  `LastFeedbackAt` 做 600 秒节流、写入 `SaveFeedback`，受理回 0（客户端据此把
  服务端时间写入 `FeedBackTime`）。
- `include/pkq/repository.hpp` / `src/repository.cpp`：`kSchemaVersion=50`；v49→v50
  新建 `feedback(id INTEGER PRIMARY KEY AUTOINCREMENT, role_id, title, content,
  created_at)` 与 `idx_feedback_role(role_id, created_at)`；新增 `SaveFeedback` 与
  `LastFeedbackAt`（`MAX(created_at)`，无行返回 `nullopt`）。
- `src/main.cpp`：`ResponseCommandFor(0x2794)==0x2795`、`0x2796==0x2797` 2 条断言。
- `tools/vertical_slice.py`：新增 `role_suggest_open` / `role_suggest` 与 3 条 110
  断言（fresh role `account+"gm110"`：open=1 + 空包/空标题/空正文/截断第二串都回
  1；中文标题/正文回 0；600 秒内重复回 1），总计 **381 PASS ×2**。
- `tools/persistence_check.py`：`SCHEMA_VERSION=50`；phase 62 三条（首条中文反馈
  落库 + SIGKILL 行/开关保持；冷却期重复提交回 1 且跨第二次 SIGKILL 仍为 1 行；
  SQL 回拨 `created_at` 601 秒后第二条受理、两条跨 SIGKILL 保持、版本 50）；总计
  **238 PASS**；v36/v37/v38 fixture 均 `DROP TABLE feedback`，v38 断言迁移重建空表。
- 规格：`M32_FEEDBACK.md`；文档同步 `M7_PERSISTENCE.md` / `HANDOFF_NEXT.md` /
  `ARM64_CHECKLIST.md` / `PLAN_B.md`。`protocol.yaml` 原条目已匹配（两串入参、
  `ReadUINT8` 应答），无改动。

### 待办

- B7：110 原 UI 待补（角色信息/详情「联系GM」入口 → `PM_LayerFeedBackMain`
  `gui_main_feedback.ccbi`、`TK_LayerChatList` GM 入口）；设备服 12381 与
  `build/libgame_fix28.so` 未触碰。下一步按 P0：**804/716/713 home 剩余 7** →
  **114 成就**。

## 2026-12-20 ★ 家园收尾 7 条（PM_HomeLandManager，schema v51）

### 结论

- 7 条 STUB 全部改为真实 handler：`cs_home_up_stage 0x5145→0x5146`、
  `cs_home_task_info 0x514B→0x514C`、`cs_home_task_operate 0x514D→0x514E`、
  `cs_home_bounty_task_info 0x5150→0x5151`、`cs_home_cirrus_info 0x5152→0x5153`、
  `cs_home_cirrus_fight 0x5154→0x5155`、`cs_home_cirrus_operate 0x5156→0x5157`、
  `cs_home_exchange 0x5159→0x515A`；7 对均相邻 +1，`frame.hpp` / `--self-test`
  与 `protocol.yaml` 无需改动。
- 线序：`cs_home_task_operate` = `{u8 op,u32 templateID,u16 count,
  count×u64 gerUID,u32 roleID}`；`sc_home_task_info` = `u16 n + n×PM_HomeTaskData`，
  `sc_home_bounty_task_info` 尾部追加 `u32 acceptNum,u32 acceptMax`；`cs_home_cirrus_operate`
  = `{u32 op,u32 index,u64 gerID}`；`cs_home_cirrus_info` = `{u32 flag,u16 n +
  n×PM_HomeCirrusData}`（flag 1 = 他人，仍发该角色 8 行；找不到才空行）；
  `cs_home_cirrus_fight` 成功 = `u8 1,u16 0 + WriteStructDatas`；`cs_home_exchange`
  = `{u32,u32}` 合计单位 ×100 点换 `20045`，单侧上限 1000；推送 `0x279F` =
  `{u32 家园点}`（`sc_role_info` 字段 51 实时同步）。
- 规则：`xml/home/home_state` 两状态 gate（state1 item 20045×990000 + build 1/2/3
  各 10 级；state2 item×2500000 + build 1/2/3 各 20 级），跨过时优先扣家园点、
  否则扣 20045，成功后 stage+1 并 pre-push `0x5142`；任务懒种子 7 自己
  `101..107` + 5 悬赏 `201..205`（`point=200000×quality`、`finish_time=3600`），
  op1 开始/op2 提交（+点并推 0x279F）/op3 停止，状态码 1/2/4/6，3 个并发悬赏上限；
  `AdvanceHomeTasks` 超时 2→3；魔藤 fight 置 `isWin=1`（isWin 3 仅 index 8 可重打），
  op1 耗体力 `1+(index-1)/2`，op2 耗钻石 `1000×index`（客户端 `getGold/getGoldBoune`
  实为钻石钱包），op3 领奖写 `isWin=3`、发物品/钻石/精灵并 diff 图鉴/宝典；
  兑换/任务/魔藤/升阶都在应答前 `SaveRole`。
- schema v50→v51：`homeland` 新增 `homeland_point`，新增 `home_task`（PK
  `(role_id,template_id)`，含 kind/state/assignee/owner/role_level/timeout/finish_time/
  ger1..3 等）与 `home_cirrus`（PK `(role_id,cirrus_index)`，is_win/timestamp/ger_id/
  cost_type，固定写 8 行）。v36/v37/v38 fixture 均清理新表/列；新增 v50 fixture
  去掉新表/列回退 `user_version=50` 启动迁移，断言回 v51、旧 homeland 行不变、
  新列默认 0、两表存在。
- `tools/vertical_slice.py` 新增 9 条 M33（fresh role `account+"hm33"`：列表种子、
  own start/stop、悬赏 cap/stop/free、commit 推送与状态 4、up_stage gate/扣点/推送、
  cirrus info/fight、op1/op3 claim、op2 钻石不足/扣费、exchange 100/unit 与 `20045`
  发放），总计 **390 ×2**（原 381 + 9）。
- `tools/persistence_check.py` `SCHEMA_VERSION=51`，phase 63 三条：新角色家园状态跨
  SIGKILL（DB `homeland_point=197500`、`home_task=12`、`home_cirrus=8`、
  `home_cirrus row=(1,ts,ger,1)`，重启后字段 51/任务 timeout+ger_uids/悬赏计数/魔藤/
  背包 20045 保持）、重启后领魔藤并再 SIGKILL 保持 `isWin=3`、v50→v51 迁移；
  总计 **241**（原 238 + 3）。
- 规格：`M33_HOME_TASK_CIRRUS.md`；文档同步 `M7_PERSISTENCE.md` /
  `HANDOFF_NEXT.md` / `ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。

### 待办

- B7：家园任务大厅 / 悬赏 / 魔藤生产 / 积分兑换原 UI 待 arm64 验收（`M33_HOME_TASK_CIRRUS.md`）；
  设备服 12381 与 `build/libgame_fix28.so` 未触碰。B8 剩余 187 条协议桩覆盖只登记、
  本轮不实施；下一步按 P0：**114 成就**。

## 2026-12-20 ★ 114 成就（xml/task type 3，无新增协议、无 schema 变更，仍 v51）

### 结论

- 114 成就复用 101 任务面板的 `cs_task_get_info 0x4E87` / `cs_task_operate 0x4E89`
  六段任务协议，不新增命令、不改 `frame.hpp` / `protocol.yaml` / `--self-test`；
  `PM_AchievementInterface`（0x72）独立窗口当前客户端无绑定，成就页签在
  `PM_LayerTaskMain` + `PM_LayerAchievementWnd`，数据在 `PM_TaskSystemInterface+0x68`。
- 205 条 type 3 条件覆盖：`104` 通关章 100 条、`300` 等级 30 条、`2012` 招财 9 条
  （既有）；新增 `2001` 战力 9 条（`FightPowerOf` = 首发精灵 `attack*2+hp`，与
  `sc_role_info`/竞技场同口径）、`2002` 竞技场名次 9 条（读 `role.pvp_best_rank`，
  初始 2000，故 20059 `(3,2000)`、20060 `(2,0)`）、`2005` 同时出战 4 条（战斗只出
  首只，有精灵进度 1）、`2202/2203` 世界首领晚/午伤害排名 7+7 条（今日
  `role_daily(key=4/3)` ≥1 且 `NanmRankOfRole <= target`；没有伤害记录返回 0，避免
  没打过的角色凭排名 1 领奖）。`409` 完美精炼、`2201` 小伙伴、`2207/2208/2225`
  精灵转生、`2224` VIP 服务端没有模型，诚实返回 `(2,0)`。
- 推送：`PM_TaskSystemInterface::updateTask` 对 type 3 的 status 3 行会播成就完成
  弹窗且没有旧状态判断，因此新增 `World::PushAchievementChange`：仅在
  `session->task_info_sent` 后工作；用 `SessionState::achievement_claimable` 按连接
  去重，只推 2→3 的新可领取行；状态不再为 3 或已领取时移除条目；`OnTaskGetInfo`
  重建集合（首次下发的 status 3 行已由客户端本次应答拿到，不再重复弹窗）。
  帧仍为 `{u8 type=3, u16 n, n×{u32 taskId,u8 status,u32 value}, u16 removed=0}`。
- 触发点：`OnBattleChallenge`（300/104/2001）、`OnBattleDungeonRaids`（300/2001）、
  `OnItemUse`/`OnGerEat`/`OnGerUpRank`/`OnGerUpIntelligence`（2001）、
  `OnPvpFight`/`FightRealRival`（2002）、`OnRoleMultiBuyEnergy` type 5（2012）、
  `OnNanmFight` 末尾（2203/2202）；均先 `SaveRole` 再推。领取继续走 `OnTaskOperate`：
  计算结果为 3 才发 xml/task 奖励并写既有 `task` 行 status 4，重复领取回当前状态 4 +
  空奖励；成就类型不跨天重置。

### 实现

- `include/pkq/domain.hpp`：`SessionState::achievement_claimable`。
- `include/pkq/world.hpp` / `src/world.cpp`：`kTaskTypeAchievement=3`、条件常量
  409/2001/2002/2005/2201/2202/2203/2207/2208/2224/2225；`EvaluateTask` 新分支与
  `nanm_rank` 参数；`NanmRankOfRole`（累计伤害严格大于自己的角色数 +1，0 伤害返回 0）；
  `PushAchievementChange`；`OnTaskGetInfo` 重建去重集合、`OnTaskOperate` 清集合；
  上述 10 处 handler 推送接入。无 schema/仓库改动。
- `tools/vertical_slice.py`：新增 3 条 114（fresh role `account+"ach114"`）：
  1. 205 条成就经 `0x4E87` 下发，20031 按 `FightPowerOf`（实测 1512/5000）、20059
     `(3,2000)`、20060 `(2,0)`、20040 `(2,1)`、未建模 4 条与 14 条午/晚排名行均
     `(2,0)`，首次查询无 0x4E8C 推送；
  2. 清完第 1 章（30001/30002）后收到唯一 type-3 帧 `{20085:(3,1)}`（removed=[]、
     帧完整消费），再打一场同一成就不会重复推送；
  3. 领取 20059 回 type 3 / status 4 + xml/task 奖励，重复领取 status 4 / 空奖励，
     `0x4E87` 保持 `20059=(4,2000)` 与 `20085=(3,1)`。
  总计 **393 PASS ×2**。
- `tools/persistence_check.py`：phase 31 增 1 条断言（pinned 12:45 世界首领战后，
  除 3004 daily 帧外还推 type-3 午间排名成就帧，仅 status 3 行且晚间 2202 行不为 3）；
  新增 phase 64 三条（fresh role `account+"ach114p"`：205 行与条件评估、20059 领取 +
  既有 `task` 行 `(4,2000)` + 重复拒绝、SIGKILL 重启后仍 `(4,2000)` 且不重复发奖）。
  总计 **245 PASS**；`SCHEMA_VERSION=51` 与迁移 fixture 不变。
- 文档：新增 `M34_ACHIEVEMENT.md`；同步 `M16_TASK.md` 条件表、`M7_PERSISTENCE.md`、
  `HANDOFF_NEXT.md`、`ARM64_CHECKLIST.md`、`PLAN_B.md`。

### 待办

- B7：arm64 原 UI 待验——101 任务面板成就页签 205 行/进度/可领取、清章后成就完成
  弹窗只弹一次、领取与重启后保持；`PM_AchievementInterface` 0x72 独立窗口无绑定
  维持现状。设备服 12381 与 `build/libgame_fix28.so` 未触碰。B8 剩余 187 条协议桩
  覆盖只登记、不实施。


## 2026-12-20 ★ M35 查看他人信息（`TK_TeamData` / `PM_SpriteKingInterface`，无 schema 变更，仍 v51）

### 结论

- 四个 STUB 改为真实 handler，均相邻 +1（`frame.hpp` / `--self-test` 无需改）：
  `cs_ger_view_other 0x28B3→0x28B4`、`cs_ger_view_other_dtl 0x28CA→0x28CB`、
  `cs_team_view_other 0x34D7→0x34D8`、`cs_team_view_other_dtl 0x34D9→0x34DA`。
  请求只取前 4 字节 `u32 roleID`（真实客户端还有 `u16 serverID` 与 1 字节尾，忽略）；
  目标支持在线或离线（`ResolveHomeRole` + SQLite `LoadRoleById`），未知 roleID 返回
  结构完整的空帧。
- `TK_DataTeamCompare::read` / `PM_RoleCompareDataMgr::Read` 布局：`u32 roleID`、
  `string name`、[详情多 `u8 sex=1`]、`u16 level`、`u128 fightPower`（= `FightPowerOf`
  首发 `attack*2+hp`）、`u16 count(≤8)` + `GerData::copyData`（复用 `WriteGerSnapshot`）、
  详情尾部 `equips=0/swaps=0/lieutenants=0`、训练师 5 标量全 0、`crystalRows=0`、
  `onlineAttrRows=0`。`TK_TeamData` 的 `0x28CA` 接收器是纯桩，故 `0x34D9` 应答空体。
- 同库多角色并列 2000 时原排序只看 role id，前 5 行永远是最早的离线角色；`PvpListBody`
  现在把在线角色优先（其后仍按 `canFight` / 名次距离 / role id），同库重启服务后
  `vs1→vs2` 全绿。
- 断言：`vertical_slice` 新增 2 条（fresh role `account+"vo"`：`0x28B3/0x34D7` 目标
  角色/精灵/空交换、自身、缺失目标、`0x34D9` 空体；`0x28CA` 详情完整骨架与缺失目标），
  总计 **395 PASS ×2**（同一 DB 重启服务两账号各跑一遍全绿；另 fresh DB 也全绿）。
  `persistence_check` phase 65 三条（目标登录后关闭 + SIGKILL，重启后另一账号经
  `0x28B3/0x34D7/0x28CA` 读回名称/等级/战力/首发精灵、`0x34D9` 空体、详情零块与
  缺失 roleID 空帧），总计 **248 PASS**，`SCHEMA_VERSION=51` 不变。
- `stub_report.py --no-log`：implemented **235** / stubs **1021**（本轮 +4）。
- 文档：新增 `M35_VIEW_OTHER.md`；同步 `M7_PERSISTENCE.md` / `M13_ARENA.md`（在线优先）/
  `HANDOFF_NEXT.md` / `ARM64_CHECKLIST.md` / `PLAN_B.md`。

### 待办

- B7：arm64 原 UI 验收（3v3 队友/排行、王者争霸分组、竞技场排行/好友等入口打开角色
  对比面板，确认渲染与返回不崩）；设备服 12381 与 `build/libgame_fix28.so` 未触碰。
- B8 剩余 183 条协议桩只登记、不批量实施；下一片优先从 `stub_report` 高调用者里选。


## 2026-12-21 ★ M36 王者争霸基础帧（`PM_LayerKingRaceInterface`，无 schema 变更，仍 v51）

### 结论

- 三个零值 STUB 改为真实 handler（响应全部相邻 +1，`frame.hpp` / `protocol.yaml` /
  `--self-test` 不改）：`cs_race2_info 0x3481→0x3482`、`cs_race2_openclose
  0x3485→0x3486`、`cs_race2_get_fight_rec 0x3496→0x3497`。
- `sc_race2_info @0x176649c` 真实消费顺序为 `u8 stage / u16 groupCount + u32×N /
  u8 signup / u8 stageFlag / u16 fighterCount + arena_fighter×N / u32 lastReplayID`；
  无赛季时回 11 字节空帧。`sc_race2_openclose` 只读 u8 丢弃，服务端归一化回显 open。
  `sc_race2_get_fight_rec @0x17669bc` 是空函数，但 `PM_KingRaceReplay` 依赖 `0x3497`
  头部重载既有 `0x348C` 20 行淘汰赛表，故应答空体。
- 原 UI 入口当前不可达：`PM_LayerKingRaceInterface::createEntryDialog @0x1764778`
  返回 0，赛场菜单无 KingRace 项；未做 arm64 验收并如实记录，不宣称闭环。
- 断言：`vertical_slice` 新增 1 条（主账号末尾），总计 **396 PASS ×2**（同库重启
  vs1/vs2 全绿）；`persistence_check` 新增 phase 66 一条（SIGKILL 前后 ack/空赛季/
  淘汰赛 20 行与角色快照不变），总计 **249 PASS**，`SCHEMA_VERSION=51` 不变。
  `stub_report --no-log`：**238 implemented / 1018 stubs**（+3）。
- 规格 `M36_KINGRACE_BASIC.md`；文档同步 `HANDOFF_NEXT.md` / `M7_PERSISTENCE.md` /
  `ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。

### 待办

- KingRace 其余高调用者命令（sign/fight/gamble/final/arena_fighter 等）仍为 STUB，
  按 stub_report 后续分片；B8 剩余 1018 条协议桩只登记。
- B7 已可达原 UI 的剩余操作项仍待补（110 GM 入口、家园剩余子命令、分解/合成提交、
  商店刷新/限购、膜拜任务战斗、M15 累计箱、M35 从其他入口打开对比面板）。


## 2026-12-21 ★ M37 公会成员权限与弹劾列表基础帧（`TK_UnionManager`，无 schema 变更，仍 v51）

### 结论

- 三个只读 STUB 改为真实 handler，均相邻 +1（`frame.hpp` / `protocol.yaml` /
  `--self-test` 无需改）：`cs_family_get_member_power 0x3426→0x3427`、
  `cs_family_impeach_list 0x344C→0x344D`、`cs_family_request_list 0x340F→0x3410`。
- `0x3427` 线序：`u16 count + count×u8`；会长（`title==1` 或
  `guild.owner_role_id==role.id`）回 `[1,2,3,4,5,6,7]`，副会（`title==2`）回
  `[2,4]`，普通成员/无公会回空。`0x344D`：无公会只回 `u8 allowed=0`；有公会回
  `u8 1 + u16 count + count×u32`，列表为所有非会长成员 roleID（供
  `TK_UnionManager::queryCanImpeach` 与 `0x25a` 成员面板入口判定）。
  `0x3410`：当前入会自动通过无待审申请，固定回 `u8 status=0 + u16 count=0`。
- 断言：`vertical_slice` 新增 3 条（公会创建/加入/解散流程内：会长权限位图、
  普通成员空权限、双方弹劾列表、解散后 allowed=0 与 request_list 合法 0/0），
  总计 **399 PASS ×2**（同库重启服务 vs1/vs2 全绿）；`persistence_check` 新增
  phase 67 一条（两账号建会/入会 + SIGKILL 重启前后 member_power/request_list/
  impeach_list 完全一致），总计 **250 PASS**，`SCHEMA_VERSION=51` 不变。
  `stub_report --no-log`：**241 implemented / 1015 stubs**（+3）。
- arm64 原 UI 验收通过（AVD `pkq` + `build/libgame_fix28.so` + `/tmp/pkq_b7.db`
  副本 `/tmp/pkq_m37_ui.db`）：`m5_launch.sh` 冷启动 `M5 PASS (error get=0)`；
  主城公会 `(888,1722)` 打开 `TK_LayerUnionMain`，服务端实收 `0x3405→0x3406`、
  `0x3426→0x3427 out=9B count=7`、`0x340F→0x3410 out=3B`；点左侧成员按钮
  （`TK_NodeUnionButton 0x25a`）实收 `0x344C→0x344D out=7B allowed=1 rows=1`，
  打开 `TK_LayerMemberManager` / `TK_LayerUnionMemberList`，渲染
  `vsh11106`（会长）/`guest_3`（成员）两行，无 SIGSEGV；截图
  `artifacts/m37_guild_members_20261221.png`；验收后恢复原 12381 服务。
- 文档：新增 `M37_GUILD_MEMBER_POWER.md`；同步 `HANDOFF_NEXT.md` /
  `M7_PERSISTENCE.md` / `ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。

### 待办

- 公会写命令（改权限、踢人、弹劾提交/处理、转让会长、审批/拒绝申请、改名/宣言等）
  仍为 STUB，按 `stub_report` 后续分片推进；B8 剩余 1015 条协议桩只登记。
- 副会 title=2 权限分支已预留但当前无创建路径；成员账号视角的弹劾按钮与提交未做
  原 UI 验收。


## 2026-12-21 ★ M38 公会管理写命令（`TK_UnionManager` / `TK_LayerUnionManager`，无 schema 变更，仍 v51）

### 结论

- 五个写 STUB 改为真实 handler，均相邻 +1（`frame.hpp` / `protocol.yaml` /
  `--self-test` 无需改）：`cs_family_kick 0x3407→0x3408`、
  `cs_family_change_notice 0x340D→0x340E`、
  `cs_family_change_member_power 0x341D→0x341E`、
  `cs_family_owner_impeach 0x3434→0x3435`、
  `cs_family_change_slogan 0x3438→0x3439`。
- 线序：`0x3408` 回 `u8 status`，成功再回 unused `u8` + 完整 `PM_FamilyInfo` 行；
  `0x340E` / `0x3439` 回 `u8 status`，成功再回 unused `u8` + 新 string；
  `0x341E` 回单个 `u8`（1 成功）；`0x3435` 回单个 `u8`（1 成功）。
- 规则：踢人需会长/副会、不能踢自己或会长、副会不能踢副会；公告/口号仅会长、
  非空且 ≤200 字节；职位 1 转让 / 2 升副会 / 3 降普通成员，仅会长可转让、副会可
  改职位、不能改自己或会长；非会长成员弹劾成功即成为新会长并把旧会长降为成员。
  全部复用 `guild` / `guild_member`，无 schema 变更，失败回滚内存并回错误码。
- 断言：`vertical_slice` 新增 5 条（公告/口号会长可改成员拒绝、升副会 `[2,4]`/
  降职空权限、成员转让拒绝、弹劾换会长与转回、第三账号入会/被踢与自踢拒绝），
  总计 **403 PASS ×2**（同库重启服务 vs1/vs2 全绿）；`persistence_check` 新增
  phase 68 两条（五条写命令 + SIGKILL 重启后回包/SQLite 一致），总计 **252 PASS**，
  `SCHEMA_VERSION=51` 不变。`stub_report --no-log`：**246 implemented / 1010 stubs**
  （+5）。
- arm64 原 UI 验收：`m5_launch.sh` 冷启动 `M5 PASS`；公会大厅打开
  `TK_LayerUnionNoticeChange` 点确定实收 `0x340D in=10B -> 0x340E out=12B`
  （status=0，DB `guild.notice='no***e38'`）；`TK_LayerUnionManager` → 公会口号 →
  `TK_LayerUnionChangeSlogan` 点确定实收 `0x3438 in=32B -> 0x3439 out=34B`
  （status=0）；截图 `artifacts/m38_guild_notice_20261221.png`；验收后恢复原 12381
  服务与 `/tmp/pkq_b7.db`。踢人/职位/弹劾按钮未逐项 UI 点击，由断言覆盖。
- 文档：新增 `M38_GUILD_MANAGEMENT.md`；同步 `HANDOFF_NEXT.md` /
  `M7_PERSISTENCE.md` / `ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。

### 待办

- 公会其余写/读命令（审批/拒绝申请、公会日志、公会改名、贡献/膜拜、仓库、
  公会战/科技等）仍为 STUB，按 `stub_report` 后续分片推进；B8 剩余 1010 条协议桩
  只登记。
- 原 UI 踢人/职位/弹劾按钮交互待 B7 或后续切片补验。

## 2026-12-21 ★ M39 公会申请 / 搜索 / 日志 / 邀请

- 六个 STUB 改为真实 handler，均相邻 +1（`frame.hpp` / `protocol.yaml` /
  `--self-test` 无需改）：`cs_family_cancel_join 0x33FF→0x3400`、
  `cs_family_agree_join 0x3401→0x3402`（复用 `JoinGuild` 写 `guild_member`）、
  `cs_family_refuse_join 0x3403→0x3404`、`cs_family_get_log_list 0x3412→0x3413`
  （空体回空体）、`cs_family_search_by_family_name 0x341B→0x341C`（原始 C 字符串
  请求、status + count + `PM_FamilySummary` 行）、`cs_family_invite_request
  0x3451→0x3452`。
- 规则：`agree_join` 仅会长、无公会目标且公会人数 <50；`refuse_join`/`invite`
  校验操作者在会与目标状态；`cancel_join` 始终回显 `u8 status,u8 flag,u32 familyID`，
  无公会角色取消已存在公会回 `0/1/familyID`；本服申请自动通过、无待审申请表；
  `get_log_list` 固定空体。
- 断言：`vertical_slice.py` 新增 4 条 M39（日志/搜索命中与未命中、邀请/取消/拒绝/
  成员同意被拒、会长同意后三人公会与双方 `0x3405`、目标退出恢复两人公会），
  同库重启服务 vs1/vs2 均 **407 PASS**；`persistence_check.py` 新增 phase 69 两条，
  总计 **254 PASS**，`SCHEMA_VERSION=51` 不变；`stub_report --no-log`：
  **252 implemented / 1004 stubs**。
- arm64 原 UI 验收：`m5_launch.sh` 冷启动 `M5 PASS`；`TK_LayerUnionMain` 点左侧
  `动态`（87,460）打开 `PM_LayerUnionLog`，实收 `0x3412 in=0B -> 0x3413 out=0B`
  （`[world] family get_log_list role=1 guild=1 rows=0`），无 SIGSEGV；截图
  `artifacts/m39_guild_log_20261221.png`；验收后恢复原 12381 服务与 `/tmp/pkq_b7.db`。
  搜索/邀请/同意/拒绝/取消申请入口需无公会账号或待审申请行，由断言覆盖。
- 文档：新增 `M39_GUILD_APPLY_SEARCH_LOG.md`；同步 `HANDOFF_NEXT.md` /
  `M7_PERSISTENCE.md` / `ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。

## 2026-12-21 ★ M40 StoneWar 基础信息帧

- `cs_stone_info 0x2A95→0x2A96`（未实现桩中调用者最多，10 callers）改为只读默认帧
  handler，无 schema/迁移/`frame.hpp`/`protocol.yaml`/`--self-test` 改动。
  帧序：`u8 isopen=0, u32 protectEndTime=0, u16 restAttackTimes=0,
  u16 maxAttackTimes=0, u32 nextRestTime=0, u16 restProtectTimes=0,
  u16 count=0, u16 tenFightUnlockLv=0`（共 19 字节），同时满足
  `PM_StoneWarData::sc_stone_info` 与 `PM_StoneWarInterface::sc_stone_info`。
- 断言：`vertical_slice.py` 新增 1 条 M40（两个账号请求并完整解析默认帧），
  同库重启服务 vs1/vs2 均 **408 PASS**；`persistence_check.py` 新增 phase 70 一条
  （SIGKILL 前后帧与角色快照一致），总计 **255 PASS**，`SCHEMA_VERSION=51` 不变；
  `stub_report --no-log`：**253 implemented / 1003 stubs**。
- arm64 原 UI：冷启动加载阶段客户端主动发送 `0x2A95 in=0B -> 0x2A96 out=19B`
  （`[world] stone info role=1 open=0 chips=0`），`frida_loading_trace2.py` 见
  `recv sc=0x2a96` 后正常进入主城；尝试从 `试炼窟` 滚动到「符文争夺」时客户端在
  `PM_NodeEntranceIndexUnit::checkWarning` 列表单元格发生 SIGSEGV（点击该行之前），
  未取得主面板截图；验收后恢复原 12381 服务与 `/tmp/pkq_b7.db`。
- 文档：新增 `M40_STONEWAR_INFO.md`；同步 `HANDOFF_NEXT.md` / `M7_PERSISTENCE.md` /
  `ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。

## 2026-12-21 ★ M41 ItemManager 装备升 / 降装（schema v52）

- 两条 STUB 改为真实 handler，均相邻 +1（`frame.hpp` / `protocol.yaml` /
  `--self-test` 无需改）：`cs_item_down_equip 0x2971→0x2972`（请求
  `{u64 gerID, u8 pos}`，成功回 `{u8 status=1, u64 gerID, u8 pos}`）、
  `cs_item_up_equip 0x2973→0x2974`（请求
  `{u64 gerID, u8 pos, u64 itemUID, u64 oldGerID}`，成功回
  `{u8 status=1, u64 gerID, u8 pos, u64 itemUID}`）；状态码
  1 ok / 2 no item / 3 no ger / 4 bad pos / 5 save fail。
- 规则：装备槽位置合法域——精灵 `1..65`，训练师伪 gerID `1000` 为
  `0x6f..0x72 / 0x79..0x7e / 0x83..0x8e`；up 先清空同 `(gerID,pos)` 旧装备再写入
  该物品记录（同件移动覆盖旧槽），down 按 `(gerID,pos)` 查记录并删除；校验顺序
  pos → ger → item；落库失败恢复内存并回 status 5。
- 持久化 schema **v51→v52**：新表
  `item_equip(role_id, item_id, ger_id, pos)`，PK `(role_id,item_id)`，
  `UNIQUE(role_id,ger_id,pos)`；v51 迁移为拥有 3503 且有精灵的旧角色补种
  `3503@第一只精灵 pos33`；`Role::equips/equips_dirty` 并入 `SaveRole` 事务，
  `LoadEquips`/`SaveEquips` 自动清失效行；`ConsumeItem` 归零同步删装备行；
  `PushBagRefresh` 在 `0x296D` 后补推全量装备（`sc_item_bag` 会清客户端 ItemData），
  `OnGerPosList` 按真实 `equips` 枚举首发精灵装备。
- 真机 bug 修复：首轮 arm64 卸装后 DB 已清但客户端槽位不刷新；核对
  `ItemManager::sc_item_down_equip @0x1da9fc8` 发现回复第二字段用于匹配
  `ItemData::getItemGerID()`，必须回 **gerID**（非 itemUID）；修正 handler 与
  `vertical_slice`/`persistence_check` 期望后重验通过。
- 断言：`vertical_slice.py` 新增 1 条 M41，同库重启服务两账号（ger 1 / 74）均
  **409 PASS**；`persistence_check.py` phase 71 五条（3 条 SIGKILL：down/up 跨 SIGKILL、二次
  SIGKILL 保持；既有 v50→v52 迁移改造；新增 v51→v52 迁移），总数 255 净 +4 到
  **259 PASS**，`SCHEMA_VERSION=52`；
  `stub_report --no-log`：**255 implemented / 1001 stubs**。
- arm64 原 UI 验收：`m5_launch.sh` 冷启动 `M5 PASS`。升装：主城队伍 → 角色装备槽
  `(84,542)` → `PM_LayerGeneralItemList` 点「换装」`(901,1941)` 实收
  `0x2973 in=25B -> 0x2974 out=18B`（`10316@pos4` 落库，截图
  `artifacts/m41_formation_equip_20261221.png`）。卸装：阵型宝石槽 `(132,808)` →
  `PM_NodeFormationEquipUnit` 点「卸下」`(953,1844)` 实收
  `0x2971 in=9B -> 0x2972 out=10B`（`item=14101@ger1 pos33`），修复后界面槽位变回
  `+`、有效星级 `1→0 / 1/4→0/4`，截图
  `artifacts/m41_gem_down_before_20261221.png` /
  `artifacts/m41_gem_down_after_20261221.png`。验收测试副本预置 Type106 阵型宝石
  `14101 火魂石LV.1`（旧 3503 属 Type65，原 UI 阵型宝石列表只筛 Type106）。验收后
  恢复原 12381 服务与 `/tmp/pkq_b7.db`（启动日志 v51→v52 迁移）。
- 文档：新增 `M41_ITEM_EQUIP.md`；同步 `HANDOFF_NEXT.md` / `M7_PERSISTENCE.md` /
  `ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。

## 2026-12-21 ★ M42 好友添加列表（`0x2DBA` → `0x2DBB`）

- `cs_friend_get_add_list 0x2DBA`（空体 → `0x2DBB`）STUB 改为真实只读 handler；
  无 schema/迁移/`frame.hpp`/`protocol.yaml`/`--self-test` 改动。
  帧序按 `TK_FriendManager::sc_friend_get_add_list -> parseExploreFriend @0x1d7485c`：
  `u16 n`，后接 n 行 `{u32 roleID, u8 isMale, u16 level, u8 title, string name,
  u128 fightPower, u32 logoutTime, string location, u32 head, u8 canAdd}`；
  本服好友模型为「其它每个 role 都是好友」，推荐列表无候选，故返回 `u16 0`（2 字节）。
- 断言：`vertical_slice.py` 新增 `friend_add_list` 解析与 1 条 M42 断言，
  同库重启服务两账号（`m42fa1`/`m42fc3`）均 **410 PASS**；
  `persistence_check.py` 新增 phase 72 一条（SIGKILL 前后帧与角色快照一致），
  总计 **260 PASS**，`SCHEMA_VERSION=52` 不变；
  `stub_report --no-log`：**256 implemented / 1000 stubs**。
- arm64 原 UI：`/tmp/pkq_m42_ui.db` 副本 + `build/libgame_fix28.so`，
  `m5_launch.sh` 冷启动 `M5 PASS (error get=0)`；`PM_LayerFriend::create(0)` 打开原层
  （默认 `create(1)` 会按 `updateTableMenu` 隐藏标签页），四标签页显示，点
  「添加好友」`(336,461)` 实收 `0x2dba in=0B -> 0x2dbb out=2B`
  （`[world] friend add list role=1 rows=0`），列表为空无 SIGSEGV；截图
  `artifacts/m42_friend_add_list_20261221.png`；验收后恢复原 12381 服务与
  `/tmp/pkq_b7.db`（v52）。
- 文档：新增 `M42_FRIEND_ADD_LIST.md`；同步 `HANDOFF_NEXT.md` / `M7_PERSISTENCE.md` /
  `ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。

## 2026-12-21 ★ M43 好友搜索（`0x2DC8` → `0x2DC9`）

- `cs_friend_explore 0x2DC8`（请求 `string` = `u16 len + bytes` → `0x2DC9`）STUB 改为真实
  只读 handler；无 schema/迁移/`frame.hpp`/`protocol.yaml`/`--self-test` 改动。
  帧序按 `TK_FriendManager::sc_friend_explore -> parseExploreFriend @0x1d7485c`：
  `u16 n`，后接 n 行 `{u32 roleID, u8 isMale, u16 level, u8 title, string name,
  u128 fightPower, u32 logoutTime, string location, u32 head, u8 canAdd}`。
- 规则：`LoadArenaRivals(role->id)` 取除自己外的持久化角色，按名字字节子串匹配；
  空查询/无命中回 `u16 0`；命中行 `canAdd=0`（本服其它 role 都已是好友）；
  `fightPower` 与好友列表行同算法（首发精灵 `attack*2+max_hp`，高 64 位 0）；
  不写库。日志 `[world] friend explore role=<id> query=<text> rows=<n>`。
- 断言：`vertical_slice.py` 抽出 `read_explore_friend_row`，新增 `friend_explore` 与 1 条
  M43 断言，同库重启双账号（`m43cc3`/`m43dd4`）均 **411 PASS**；
  `persistence_check.py` 新增 phase 73 一条（SIGKILL 前后命中 1 行/未命中 0 行与搜索账号
  快照一致），总计 **261 PASS**，`SCHEMA_VERSION=52` 不变；
  `stub_report --no-log`：**257 implemented / 999 stubs**。
- arm64 原 UI：`/tmp/pkq_m43_ui.db` 副本 + `build/libgame_fix28.so`，
  `m5_launch.sh` 冷启动 `M5 PASS (error get=0)`；`PM_LayerFriend::create(0)` 打开原层 →
  「添加好友」标签 `(336,461)` → 搜索框输入 `vsi2742`（原生 IME 需 Enter 提交并再次隐藏
  SDK 红包浮层）→ 点「搜索」`(937,1970)`，实收 `0x2dc8 in=9B -> 0x2dc9 out=46B`
  （`[world] friend explore role=1 query=vsi2742 rows=1`）；原列表画出
  `vsi2742 / 在线 / 等级:3 / 战斗力:1.99千 / 邀请` 一行、无 SIGSEGV；截图
  `artifacts/m43_friend_explore_20261221.png`；验收后恢复原 12381 服务与 `/tmp/pkq_b7.db`。
- 文档：新增 `M43_FRIEND_EXPLORE.md`；同步 `HANDOFF_NEXT.md` / `M7_PERSISTENCE.md` /
  `ARM64_CHECKLIST.md` / `PLAN_B.md`。

## 2026-12-21 ★ M44 王者Boss折扣券信息（`0x4895` → `0x4896`）

- `cs_titleboss_discount_ticket_info 0x4895`（请求 `u32 selector` → `0x4896`）STUB 改为真实
  只读 handler；无 schema/迁移/`frame.hpp`/`protocol.yaml`/`--self-test` 改动。
  帧序按 `PM_ThemeBossManager::sc_titleboss_discount_ticket_info @0x1d05310`：
  `u32 scalar`，`u16 n1 + n1 × {u64 ticketID, u32 configID, u32 usedFlag, u32 field3,
  u32 field4, u8 state}`，`u16 n2 + n2 × 同行`；本服无折扣券持有模型，全 0 空帧 8 字节。
- 断言：`vertical_slice.py` 新增 `read_discount_ticket_row`/`titleboss_discount_ticket_info`
  与 1 条 M44 断言，同库重启双账号（`m44aa1`/`m44bb2`）均 **412 PASS**；
  `persistence_check.py` 新增 phase 74 一条（SIGKILL 前后 8 字节空帧与角色快照一致），
  总计 **262 PASS**，`SCHEMA_VERSION=52` 不变；`stub_report --no-log`：
  **258 implemented / 998 stubs**。
- arm64 原 UI：`/tmp/pkq_m44_ui.db` 副本 + `build/libgame_fix28.so`，
  `m5_launch.sh` 冷启动 `M5 PASS (error get=0)`；主城顶部充值入口
  `PM_ChargeEntry (965,466)` 打开原充值面板，实收 `0x4895 in=4B -> 0x4896 out=8B`
  （日志两次 `[world] titleboss discount ticket info role=1 selector=0 rows=0/0`），
  8 张充值卡均显示「可用代金券：0」、无 SIGSEGV；截图
  `artifacts/m44_titleboss_discount_tickets_20261221.png`；验收后恢复原 12381 服务与
  `/tmp/pkq_b7.db`（启动日志 `[db] schema at version 52 (was 52)`）。
- 文档：新增 `M44_TITLEBOSS_DISCOUNT_TICKET_INFO.md`；同步 `HANDOFF_NEXT.md` /
  `M7_PERSISTENCE.md` / `ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。

## 2026-12-21 ★ M45 拳动信息（`0x5CF9` → `0x5CFA`）

- `cs_punch_info 0x5CF9`（空请求 → `0x5CFA`）STUB 改为真实只读 handler；
  无 schema/迁移/`frame.hpp`/`protocol.yaml`/`--self-test` 改动。
  帧序按 `PM_PunchManager::sc_punch_info @0x1c94858`：
  `u32 startTime + u32 endTime + u8 fightCount + u16 n1 + n1 × {u64 roleID}
  + u16 n2 + n2 × {u32 monsterID, u8 p1, u8 p2, u8 visible}`；本服无拳动活动模型，
  返回关闭态 13 字节全 0 帧（`isOpen` 的 `start<=now<=end` 为假，入口隐藏）。
- 断言：`vertical_slice.py` 新增 `punch_info` 解析与 1 条 M45 断言，同库重启双账号
  （`m45aa1`/`m45bb2`）均 **413 PASS**；`persistence_check.py` 新增 phase 75 一条
  （SIGKILL 前后 13 字节关闭态帧与角色快照一致），总计 **263 PASS**，
  `SCHEMA_VERSION=52` 不变；`stub_report --no-log`：**259 implemented / 997 stubs**。
- arm64 原 UI：`/tmp/pkq_m45_ui.db` 副本 + `build/libgame_fix28.so`，
  `m5_launch.sh` 冷启动 `M5 PASS (error get=0)`；冷启动到主城期间客户端 3 次发
  `0x5cf9 in=0B -> out=13B`（日志 3 次
  `[world] punch info role=1 open=0 fights=0 ranks=0 icons=0`），主城正常渲染、
  活动入口按关闭态隐藏、无 SIGSEGV；截图 `artifacts/m45_punch_info_20261221.png`；
  验收后恢复原 12381 服务与 `/tmp/pkq_b7.db`（启动日志
  `[db] schema at version 52 (was 52)`）。
- 文档：新增 `M45_PUNCH_INFO.md`；同步 `HANDOFF_NEXT.md` / `M7_PERSISTENCE.md` /
  `ARM64_CHECKLIST.md` / `PLAN_B.md` / `NEXT_STEP.md`。

## 2026-12-21 ★ B7 原 UI 推进：115 分解炉提交 + 103 合成炉随机合成（零金币成本 bug 修复）

- 115 分解炉：`/tmp/pkq_b7_m29.db` 副本 + `build/libgame_fix28.so` 冷启动
  `M5 PASS (error get=0)`；主城横向滑到合成炉 → 分解炉 `PM_LayerResolveMain`
  （进入时客户端发 `0x299B/0x299D` 成本查询）。点材料环空槽打开
  `PM_LayerResolvePackage`，切「训练师装备」选 15618「精灵王的手表」（5 星）
  确定，面板显示评分 2000/史诗；点分解经高星确认后实收
  `0x2994 in=11B -> 0x2995 out=26B`，日志
  `[world] item decompose role=1 entries=1 furnace=1 id=1 badge=819 resolve=124 items=1`，
  推 `0x2984/0x296D/0x277D/0x277F/0x27C3/0x27D8`；奖励弹窗 徽章*819 /
  奥义结晶*124 / 超级能量源矿*18。DB：消耗 15618×1，增 20104×18，徽章
  2220→3039，resolve_coin 0→124。截图
  `artifacts/b7_20261221/m29_decompose_pick_20261221.jpg` /
  `m29_decompose_reward_20261221.jpg`。
- 103 合成炉：原 UI 随机合成放入 5 件 3 星牧神装备（图腾/黄金之心/山羊角/
  面具/铁甲），显示 `4星 装备+0`、金币消耗 0。首轮 `0x3391` 被拒且 DB 不变，
  根因 `PlanRandomCombine` 把 `RandomCombine` 的合法 0 成本当非法；新增
  `Catalog::HasRandomCombineCost`，改用存在性校验后重启重试成功：实收
  `0x3391 in=46B -> out=1B`，日志
  `[world] combine do role=1 kind=2 p2=0 p3=2 n=5 gold=0 gers+0 items+1`，
  推 `0x3394 out=13B`，弹窗「恭喜主人获得」（兔，品阶+4、等级 0）；DB 消耗
  10314..10318 各 1，新增 20303×1，金币不变。截图
  `artifacts/b7_20261221/m30_compose_random_pick_20261221.jpg` /
  `m30_compose_random_ready_20261221.jpg` /
  `m30_compose_random_reward_20261221.jpg`。
- 测试：`tools/vertical_slice.py` 增 1 条 category-2 3 星零金币随机合成回归，
  同库重启双账号 `m30zeroa`/`m30zbb2` 各 **414 PASS**；`persistence_check`
  **263 PASS**；`stub_report --no-log` **259 implemented / 997 stubs**；build /
  `--self-test` / ctest 1/1 全绿；schema 仍 v52。验收后恢复 12381 原服务与
  `/tmp/pkq_b7.db`。B7 未勾项剩 5 项（103 子面板、109 子操作、404 子操作、
  110 联系GM、家园 7 条子操作）。

## 2026-12-21 ★ B7 原 UI 验收：109 商店补齐（无代码/schema 变更，仍 v52）

- 环境：`/tmp/pkq_b7.db` 复制为 `/tmp/pkq_b7_m28ui.db`（role1 `vsh11106` 置
  gold=100000000、diamond=20000、union_coin=1000，清空 `shop_refresh`/
  `shop_limit_use`），临时 12381 服务指向副本，`m5_launch.sh` 冷启动
  `M5 PASS (error get=0)`；原 `/tmp/pkq_b7.db` 未触碰。
- 启动加载期间客户端自动发 `0x2657 in=0B -> 0x2658 out=2B`；`cs_shop_encounter`
  建立 6666/50000 刷新计时（`[world] shop encounter role=1
  mystery_refresh=1797868800 union_refresh=1797868800`）。
- 公会商店：主城公会 `(888,1722)` → 公会大厅 → 公会商店 `(150,1400)` 打开
  `TK_ShopMain`/`PM_UnionShop`，切「限时打折」显示刷新按钮/`消耗 50`；点刷新实收
  `0x29e0 in=2B -> 0x29e1 out=1461B`，日志
  `[world] shop refresh role=1 shop=50000 refresh=1797883348` + 推 `0x2778`；
  DB `union_coin 1000->950`、`shop_refresh(1,50000)=1797883348`（now+6h）；
  重进页面显示 950 与 `05时50分...后刷新`。截图
  `artifacts/b7_20261221/m28_shop_union_panel_20261221.jpg` /
  `m28_union_refresh_20261221.jpg`。
- 神秘商店：顶部 ICON 切「神秘商店」（`TK_ShopMystery`，1/1 限购行正常），点刷新
  实收 `0x29e0 in=2B -> 0x29e1 out=85B`，日志
  `[world] shop refresh role=1 shop=6666 refresh=1797883392` + 推
  `0x277d/0x277f/0x27c3`；DB `diamond 20000->19950`、
  `shop_refresh(1,6666)=1797883392`，重进显示 19950 与 6h 倒计时。截图
  `artifacts/b7_20261221/m28_mystery_refresh_20261221.jpg`。
- 种子列表：主城右滑 → 种植园 `(469,1399)` 进家园即实收 `0x29e7 in=0B ->
  0x29e8 out=72B`（`[world] shop seed rows=5`）；点左上「商店」打开
  `PM_LayerHomeShop` 再次实收 `0x29e7->0x29e8 out=72B`，显示魔法金豆/海星紫晶/
  神奇果豆/觉醒矿晶/进阶矿晶 5 行（price=0 与 XML 一致）；截图
  `artifacts/b7_20261221/m28_seed_shop_20261221.jpg`。
- 支付页刷新：主城顶部充值 `(965,466)` 打开 `PM_ShopPay`，实收 `0x2ebc in=0B ->
  out=4B`（0x2793）并二次触发 `0x4895 in=4B -> 0x4896 out=8B`（日志两次
  `[world] titleboss discount ticket info role=1 selector=0 rows=0/0`）；8 档充值
  卡与「可用代金券：0」正常渲染；截图
  `artifacts/b7_20261221/m28_pay_page_20261221.jpg`。
- 限制项：`cs_shop_family_limit_info/lilmit_buy` 在 readable 全量函数中只有
  `TK_ShopManager` 定义/收发，`PM_UnionShopInfo` 没有 UI 调用者，原 UI 不可达，
  继续由 `vertical_slice`/`persistence_check` 覆盖；`cs_shop_set_pay_type 0x29EC`
  只存在于支付链路，本轮未点支付按钮。
- 基线未变：`vertical_slice` **414 ×2**、`persistence_check` **263**、
  `stub_report --no-log` **259/997**，schema 仍 v52；验收后恢复原 12381 服务
  与 `/tmp/pkq_b7.db`（启动日志 `[db] schema at version 52 (was 52)`）。
- 文档同步：`M28_SHOP_FULL.md` / `ARM64_CHECKLIST.md`（109 勾选 + 记录）/
  `HANDOFF_NEXT.md` / `M7_PERSISTENCE.md` / `PLAN_B.md`（session 66）/
  `NEXT_STEP.md`。

## 2026-12-21 ★ B7 原 UI 修正：404 膜拜刷新激活任务 + 任务卡/挑战/领取

- 真机验收发现真实 bug：`TK_LayerUnionOrz` 的「刷新」按钮只画在激活任务卡上，
  `onUpdateTaskClicked` 发 `cs_family_worship type=2`；旧 `OnFamilyWorship` 在
  `worship_task_id != 0` 时一律回 result 6，所以原 UI 永远无法刷新。修正
  `src/world.cpp`：type2 在金币足够且存在下一条可换任务时，扣 1000 金币、替换激活
  任务并清 `worship_task_fought/worship_fight_reward`，有旧任务时先 pre-push `0x4E8C`
  移除旧行、回包后再推新行；无其它可换任务/金币不足仍拒绝。
- 断言：`vertical_slice` 新增 fresh role `account+"w404r"` 断言（61001 激活时 type2
  -> 61002、金币 -1000、diamond 不变、`info 1/1/5`、`rows=[(61002,3,1)]`、推 0x4e8c
  与钱包），同库重启双账号均 **415 PASS**；`persistence_check` 新增 phase 76 一条
  （61001 -> active refresh 61002、DB `(61002,2,0,0,99000)` / guild `(1,5)` 跨
  SIGKILL 保持），总计 **264 PASS**；`stub_report --no-log` **259/997**；build /
  `--self-test` / ctest 1/1 全绿。
- arm64 原 UI：副本 `/tmp/pkq_b7_m31ui.db`（role1 gold=98236974 金币、diamond=20000、
  激活 61001/seq16、guild pool=10000）；公会 `(888,1722)` → 钻石神殿 `(853,388)`，
  初始任务卡 61001；点「刷新」实收 `0x343a in=1B -> 0x343b out=6B`，日志
  `[world] family worship role=1 type=2 ok task=64001 from=61001 gold=98235974`，
  pre-push `0x4e8c` out=9B + pushes `0x277d/0x277f/0x27c3` + `0x4e8c` out=14B，卡片换成
  「以武会友」（目标挑战钻石兽、奖励*0、0/1）；关剧情后点「开始挑战」实收
  `0x343c in=0B -> 0x343d out=238B`，日志
  `family worship fight role=1 guild=1 task=64001 seed=4294967297 win=0 damage=487
  reward=4 pool=10000`，推 `0x3441/0x4e8c`，战斗界面帝牙卢卡对妙蛙种子；点「跳过」
  结算（伤害 487/100%）并「确定」返回；关闭重开钻石神殿，卡片显示 `奖励*4、1/1`
  与「领取奖励」；点领取实收 `0x4e89 in=5B -> 0x4e8a out=13B`，日志
  `task operate role=1 op=2 task=64001 type=6 ... diamond=4 ... wor=1`，推
  `0x4e8c/0x3442/0x3441/0x277d/0x277f/0x27c3`。DB role `gold=98235974`（刷新扣
  1000）、`diamond 20000->20004`、`worship_task_id=0, worship_seq=17, fought=0,
  reward=0`，guild `worship_reward 10000->9996, worship_times=5`，
  `task(1,64001)=status 4 day=20261221`。截图
  `artifacts/b7_20261221/m31_worship_task_refresh_20261221.jpg` /
  `m31_worship_fight_20261221.jpg` /
  `m31_worship_claim_ready_20261221.jpg` /
  `m31_worship_claimed_20261221.jpg`。
- 验收后恢复 12381 原服务与 `/tmp/pkq_b7.db`（日志 `[db] schema at version 52
  (was 52)`；原库 role1 `gold=98236974 diamond=13280` 未动）。B7 未勾项剩 3 项：
  103 其余子面板、110 联系GM 入口、家园 7 条子操作。
- 文档同步：`M31_WORSHIP.md` / `ARM64_CHECKLIST.md`（404 勾选 + 记录）/
  `HANDOFF_NEXT.md` / `M7_PERSISTENCE.md` / `PLAN_B.md`（session 67）/
  `NEXT_STEP.md`。

## 2026-12-22 ★ B7 收尾：M33 任务状态机 + M30 合成炉全子面板 + 110 不可达记录

- 代码提交 `5a234da feat(m33)`（4 files，+808/-284）：
  - M33 家园任务状态机：`OnHomeTaskOperate` op1 自己 state1→2 / 公共悬赏
    state1/3→4（上限 3、满回 6）、op2 自己 state1→3 上架悬赏不发点、op3 自己
    state2→1 或悬赏 state4→3；`AdvanceHomeTasks` 按到期状态发家园点/重置并
    pre-push `0x279F`，kind0 成功 pre-push `0x514C`；`EnsureHomeTasks` 公共悬赏
    种子 state3 并标 `homeland_dirty`；`OnHomeUpStage` 保持优先扣点/否则扣 20045
    口径并由断言覆盖（stage1 消耗 20045×990000、不推点、推 0x5142）。
  - M33 持久化：phase 63 重写 3 条（任务状态机 + 计时结算 + 魔藤领奖两次
    SIGKILL + v50→v51 迁移），总计 **266 PASS**。
  - M30 合成协议修复：kind3 72专场 `PlanRandom72`（3 件同星，category1 限
    2 转质量 20 精灵）、升星石 star5/6 固定 10M/50M 且 family 内可混 type、
    mega info 20 行带基础精灵行、mirror convert 用模板星级且 commit 保持质量、
    Type-94/106 同 Type-105 拆行、`WriteRewardInfo` 精灵行序 `(level,star,typeID)`、
    kind6/7 copy uid 归一化、移除精灵后推 `0x28AC` 全量队伍。
  - 断言/基线：`vertical_slice.py` 覆盖任务状态机/72专场等，当前 **418 ×2**
    （同库重启两轮均 `418 PASS / 0 FAIL`）；`persistence_check --port 12388
    --db /tmp/pkq_pc_m33_final.db` 末行 `ALL CHECKS PASSED`（266）；
    `stub_report.py --no-log` 259 implemented/997 stubs；build / `--self-test` /
    ctest 1/1 全绿；schema v52。
- arm64 原 UI（2026-12-21/22）：
  - M33 家园：任务大厅/悬赏面板、`0x514D` 状态机流程、魔藤 `0x5152/0x5154/
    0x5156` 战斗·体力生产·领奖、`0x5159` 兑换通过（截图
    `artifacts/b7_20261221/m33_home_cirrus_*.jpg`、`m33_home_task_hall_20261221.jpg`、
    `m33_home_exchange_20261222.jpg`）；`cs_home_up_stage 0x5145` 不可达：唯一调用点
    `PM_LayerHomeLandBook::onLevelUpClick`，面板仅由
    `PM_LayerHomeMainStruct::onWorkBookClick` 打开而 struct 只在
    `PM_LayerHomeLandBook::onCloseClick`/`toGoHome` 创建；`PM_LayerHome::initFunctions`
    无 401 绑定，主城 UI 树无 401/家园节点（仅种植园建筑）；截图
    `artifacts/b7_20261221/m33_up_stage_main_city_20261222.jpg`。
  - M30 合成炉全部子面板通过（截图 `m30_compose_72_*`、`m30_compose_all`、
    `m30_compose_mega_*`、`m30_compose_mirror_*`、`m30_compose_stone_ready`、
    `m30_compose_kind7_*`、`m30_compose_trainerz_*`、`m30_compose_alpha_*`、
    `m30_compose_evolution_*`、`m30_compose_nirvana_*`、`m30_compose_random_ger`）。
  - M32 110 联系GM 原 UI 不可达：角色信息面板正常打开/切页/关闭但无可见 GM 入口；
    CCB `gui_main_role_information.ccbi` 有 `onConnectGM`/`new_btn_gm01.png`，Frida
    找到 `CCMenuItemImage fn=0x16d18a8`（tap=(915,1025)、enabled=1）但上层 `CCMenu`
    的父 `CCNode visible=0`；同区域 ThemeBoss 菜单（`fn=0x16d2104`，tap=(904,995)）
    接收点击只发 `0x4859 cs_titleboss_show_history`，对 `(915,1025)/(915,1052)` 等
    测试无 `0x2794/0x2796`，`feedback` 写入 0；新聊天 `PM_LayerRoomChatMain` 无
    GM/反馈 tab，旧 `TK_LayerChatList` 在屏外 (1552,771)。截图
    `artifacts/b7_20261221/m32_feedback_role_info_no_entry_20261222.jpg` /
    `m32_feedback_chat_tabs_no_gm_20261222.jpg`；结论为不可达，不记通过（协议/持久化
    仍由 M32 既有断言覆盖）。
- 环境恢复：杀测试服务 12387/12388 与临时 12381 测试库服务，重启原 12381
  `./build/pkq-server --port 12381 --http-ports 80,11010,12380 --advertise-ip
  127.0.0.1 --db /tmp/pkq_b7.db`（pid 19389，日志 `/tmp/pkq_b7_restore.log` 第 21 行
  `[db] schema at version 52 (was 52)`）；确认仅剩 1 个 `pkq-server` 进程，
  `adb reverse --list` 含 tcp 80/11010/12380/12381，emulator-5554 在线保留。
- 文档同步：`M33_HOME_TASK_CIRRUS.md` / `M30_COMBINE.md` / `M32_FEEDBACK.md` /
  `M7_PERSISTENCE.md` / `ARM64_CHECKLIST.md` / `HANDOFF_NEXT.md` /
  `PLAN_B.md`（session 68）/ `NEXT_STEP.md`。
