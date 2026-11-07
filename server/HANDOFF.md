# 交接文档（HANDOFF）

> **⚠️ 这份文件是历史档案，不是上手入口。**
>
> - 上手：`HANDOFF_PROMPT.md`（开机词）→ `HANDOFF_NEXT.md`（唯一现状摘要）
> - 查"为什么这么判断"：`NEXT_STEP.md`（证据流水账，正序，新条目追加在末尾）
> - 各里程碑规格：`HANDOFF_M5.md` / `HANDOFF_M6.md` / `M7_PERSISTENCE.md` /
>   `M8_DUNGEONS.md` / `M9_ECONOMY.md` / `M10_MAIL.md`
>
> 本文件保留 2026-10-26 / 10-28 两轮的环境与踩坑记录（QuickSDK 登录、服务端→客户端
> 的帧头差异、模拟器重启恢复手法），这些坑**仍然有效**；但下面 §0 的「一句话现状」
> 是 2026-10-28 的快照，**已停止更新**：当时「卡在实验室选精灵、未进主城」的问题
> 早已解决，现在真机可以冷启动进主城、打副本/世界BOSS/邮件/商店，
> 现状见 `HANDOFF_NEXT.md` §1。

---

## 0. 一句话现状（2026-10-28 快照，仅供追溯）

真客户端已经**完整走完登录握手并建好角色**：HTTP 登录 → 选服 → TCP → `cs_version`
→ `cs_account_login` → 角色创建（`cs_rolename_check` / `cs_account_create`）
→ 选初始精灵（`cs_trSpecial_select` / `cs_role_select_ger`）→ 加载链 70+ 条命令
（`loading index 0..14` 全部就绪）。心跳双向稳定，连接不再断。

上一轮那个「版本回包不被分发」的卡点**已经定位并修掉**：
**服务端 → 客户端用的是另一种帧头**（`[u32 BE 总长][u8 kind][u16 cmd]`），
不是客户端发请求时的 `[u16 总长][u8 flag][u16 cmd]`。
详见 §4 与 `../reverse/work/FRAME_FORMAT.md` §7。

**当前卡点**：加载链已能全部应答（单次登录最多 ~1027 条命令全部 out>0 或按名单静默），
HTTP 层的 `accounttype` 缺字段卡点也已修掉（见 §4.2b）。客户端流程能走完
forge 登录 → 选服 → TCP 登录链 → 选精灵 → `cs_role_select_ger`，但画面停在
实验室选精灵场景，**尚未进入主城**。

**2026-10-28 #24 续的状态**（重要，别被上一段误导）：
- 初始精灵 `gerID` 恒 0 的根因已修（`SaveGers` 新行改走 INSERT 回填 rowid），
  `cs_ger_pos_list (0x28ab)` 也从 2 字节桩换成了按 `sc_ger_pos_list @0x1e80b14`
  真实布局的应答（`World::OnGerPosList`）。两项都有字节级依据，见 `NEXT_STEP.md`。
- 但**最近两轮真客户端都没能重新进到加载链**：forge 报 `fire 1 -> ok` 后，焦点
  一直留在 `com.quickgamesdk.activity.LoginActivity`，服务端新日志只有
  `minres.json`，`cmd=` 计数 0。这是环境/交互问题，不是协议问题，
  已写成 §5 的第 0 条待办。
- 模拟器重启（`adb reboot`）可修「`TK_SDKManager::getInstance` 全局槽是垃圾值
  → 同一条指令 access violation」；但 `reboot` 后需要重跑 `adb root`、
  重起 frida-server、重设 `net.dns1`、重做 `adb reverse tcp:80`。
- **不要把 QuickSDK 域名写进 hosts 指向真实 IP**：客户端会拿到真实服务器列表，
  然后去连真服，再不连我们的 12380。正确状态是保持原始 hosts，
  让这些域名解析失败，SDK 依然能初始化并弹登录框。

---

## 1. 目录

```
~/pi-cwd/20261023/pkq/
├── README.md              顶层索引
├── reverse/               逆向工作区
│   ├── rxjlw_971_quickgame.apk   目标 APK（1.29GB, v9.7.1 光环版）
│   ├── REPORT.md                 APK 体检报告
│   └── work/
│       ├── libgame_arm64.so      核心 ELF（44MB，99,344 dynsym）
│       ├── decoded_xb/           1,033 张解密数据表
│       ├── FRAME_FORMAT.md       帧格式结论
│       ├── NATIVE_FINDINGS.md    libgame.so 侦察
│       └── TABLE_INDEX.md        数据表索引
└── server/                ← 主要工作区
    ├── HANDOFF.md         ★ 本文件
    ├── CLIENT_HARNESS.md  真客户端环境与手法
    ├── NEXT_STEP.md       实验记录（字节级证据 + 排除表）
    ├── PROTOCOL_REAL.md   反编译得到的真实协议（11 节）
    ├── MVP.md / ARCHITECTURE.md / ECONOMY.md / UPGRADE_COST.md
    ├── protocol.yaml      1,354 条命令契约
    ├── include/pkq/ src/ tools/ ghidra-scripts/ artifacts/ .venv/
    └── build/
```

---

## 2. 服务端：怎么跑

```bash
cd ~/pi-cwd/20261023/pkq/server

cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build -j
./build/pkq-server --self-test                 # 契约 + 帧编解码自检
ctest --test-dir build --output-on-failure
python3 tools/vertical_slice.py 12380 tester   # 13 项二进制协议断言（需先起服务）

# 完整形态：游戏口 + 资源口 + 账号口
./build/pkq-server --port 12380 --http-ports 80,11010 --advertise-ip 127.0.0.1
```

同一端口（`--port`）**先答 HTTP 登录、后走二进制帧**，用首字节嗅探区分（`LooksLikeHttp`）。

### 2.1 已实现的真实 HTTP 契约（全部实测过）

| 请求 | 回包 |
|---|---|
| `GET /&devid=<uni>&version=<ver>&qdevid=<dev>` | `{"result":0,"accid":…,"uid":…,"valid_time":…,"server_list":"…","login_history":"","age":0,"login_ticket":…}` |
| `GET /select?accid=&serverID=` | `{}`（**客户端不解析这个回包**，回调字段被清零） |
| `GET /update_new?name=&projectID=` | `{"result":0,"type":"0","title":"","url":"","content":"","button1":"","button2":""}` |
| `GET /pm/chn/NewRes/minres.json` | `{}` |
| `GET /notice`、`/privacy_policy`、`/server_list` | 简化 JSON |

**三个必须记住的字段约束**：

1. `login_history` **必须留空** —— 非空会让 `parseLatestServerIDs2` 返回非 0，
   `initList` 里那条 `cbnz` 直接中断整条链；
2. `server_list` 是**逗号分隔、每台服 5 个字段**：
   `status,display,id,port,ip`，其中
   `status` 实测语义 `0=爆满 / 1=维护 / 2=新(正常)`；
3. `/update_new` 的 `type` **不可缺** —— 客户端对它做 `atoi(asCString())` 且不判空，
   缺了直接 SIGSEGV（崩在 `onVersionHttpMsgRecv+284`）。

### 2.2 二进制协议（真机验证过）

**两个方向的帧头不一样**，这是全项目最贵的一课：

```
客户端 → 服务端：[u16 BE 总长][u8 flag][u16 BE cmd][payload]   总长含 2 字节自身，flag 恒 0
服务端 → 客户端：[u32 BE 总长][u8 kind][u16 BE cmd][payload]   总长含 4 字节自身，kind 0=明文
应答：cmd = 请求 cmd + 1
```

客户端 recv 线程（`0x112ac98` → `0x112a744`）把前 4 字节读成 **u32 BE 总长**，
再读 `总长-4` 字节，然后 `cmd = (buf[1]<<8)|buf[2]`、`buf[0]` 是 kind
（`1` = zlib，其后 `[u32 解压后长度][deflate 数据]`）。handler 拿到的 SerBuffer 是
`[u16 长度前缀][kind][cmd][payload]`（`SerBuffer::Write` 自己加的长度前缀）。

| 命令 | 值 | 回包要求（实测） |
|---|---|---|
| `cs_version` | `0x300D` | `u8 result(=1)` + `u16 等级上限` |
| `cs_account_heart` | `0x271D` | **`u32 服务器时间`**（为 0 会刷 `server time < 0` 并丢心跳计数）|
| `cs_account_login` | `0x2711` | `u16 result(=1)` + `u8×3` + token + 角色快照（92B 左右）|
| `cs_rolename_check` | `0x2720` | `u8 1` = 名字可用；客户端收到 1 立刻自动发 `cs_account_create` |
| `cs_account_create` | `0x2713` | `u8 1` = 建号成功；客户端随后自动发 `cs_trSpecial_select` |
| `cs_role_select_ger` | `0x27C6` | 请求 `u16 精灵 type_id`；回 `u8 1` 后客户端发 `cs_role_info`/`cs_ger_info`/`cs_ger_pos_list` 并离开创建场景 |

### 2.3 调试开关（服务端）

| 环境变量 | 作用 |
|---|---|
| `PKQ_DUMP=1` | 打印每帧收发的原始字节（hex） |
| `PKQ_REPLY_FRAME=legacy` | 回包改回旧的 `[u16 len][u8 flag]` 帧头（只给老工具用） |
| `PKQ_REPLY_FLAG=n` | legacy 帧头的 flag 字节 |
| `PKQ_REPLY_DELAY_MS=n` | 所有回包延迟 |
| `PKQ_HEART_DELAY_MS=n` | 只延迟心跳回包 |
| `PKQ_VERSION_LEN_SWEEP=1` | `cs_version` 回包载荷长度按 3/9/17/33/65 轮转（历史实验，留作排查）|

---

## 3. 客户端联调：已经打通到哪一步

### 3.1 一次性环境准备（细节见 `CLIENT_HARNESS.md`）

```bash
export PATH="$HOME/android-sdk/platform-tools:$HOME/android-sdk/emulator:$PATH"
# 模拟器必须软件渲染，否则 glGetUniformLocation 报 0x501、画面全黑
emulator -avd pkq -writable-system -no-snapshot -no-boot-anim -gpu swiftshader_indirect

adb root && adb remount
adb install -r -t -g ~/pi-cwd/20261023/pkq/reverse/rxjlw_971_quickgame.apk

# 客户端走 127.0.0.1（adb reverse），避免模拟器 NAT 抖动
adb reverse tcp:12380 tcp:12380 && adb reverse tcp:11010 tcp:11010 && adb reverse tcp:80 tcp:80

# frida 必须 16.x（17.x 把 Java bridge 拆出去了）
nohup adb shell /data/local/tmp/frida-server > /tmp/pkq_fs.log 2>&1 &
```

### 3.2 客户端补丁（三个，全部落在 `lib/*.so`，不用重签）

```bash
python3 tools/patch_client.py --host 127.0.0.1 --out build/libgame_patched.so  # 后端 URL -> 本机
python3 tools/patch_so.py --host 127.0.0.1 --port 12380 --out build/libgame_local.so --push
```

`patch_so.py` 做三件事：

1. `getServerIP/getServerIP6` → `adrp/add/ret` 指向固定串 `"127.0.0.1"`（写在改短 URL 留下的 NUL 空洞里）
2. `getServerPort/getServerPort6` → `movz w0,#12380; ret`
3. `cs_version()` 里**三处** `isAlive()` 守卫（`0x1d068a4 / 0x1d068b0 / 0x1d068bc`）→ `nop`，
   强制每次都注册 `12302` 处理器

> ⚠️ **不要改 `base.apk`**：即使只改 STORED 资产并修好 CRC，v1 签名失效，
> 系统下次开机把整包删掉（实测过）。只改 `lib/*.so` 是持久的。

### 3.3 跑一轮（脚本化）

**代理必须先修好超时**（`tools/byte_proxy.py` 已改成接完就 `settimeout(None)`）：
旧版的 5 秒 `recv` 超时会让空闲超过 5 秒的会话直接断开，心跳间隔 10 秒，
等于每次心跳前就把连接砍了 —— 客户端会看着像"服务器断开"。

```bash
# 服务端 + 逐字节代理（12380 是客户端连的端口，12381 是真服务端）
cd ~/pi-cwd/20261023/pkq/server
./build/pkq-server --port 12381 --http-ports 80,11010 --advertise-ip 127.0.0.1 &
python3 tools/byte_proxy.py --listen 12380 --target 12381 &

adb shell am start -n net.crimoon.pm.quickgame/com.crimoon.common.SplashActivity
sleep 40
adb shell input tap 562 1917        # 标题界面「进入游戏」
sleep 4
/tmp/pkq-venv/bin/python tools/frida_forge_once.py --refire 0 --settle 4
sleep 2
adb shell input tap 539 1917        # 选服界面「进入游戏」
sleep 10
adb shell input tap 537 2070        # 角色创建界面「创建角色」（会先发 cs_rolename_check）
sleep 5
adb shell input tap 486 971         # 选初始精灵：点左上那只（妙蛙朵）
sleep 3
adb shell input tap 538 2106        # 精灵详情页「确定」-> cs_role_select_ger
```

> 模拟器崩溃/重启后要重新 `adb root`（会重启 adbd，`adb reverse` 全部丢失）+ 重新 `adb reverse`。
> 一次会话只能 forge 一次；场景切换后客户端会自己重连，不用再 forge。

`frida_forge_once.py` 做的事：替换 `OCandCppHelper::getUniString/getQDevid` 为常量，
然后纯 native 调 `TK_SDKManager::login(CCArray(["", "pkqtest001"]))`，
模拟渠道登录回调，再把游戏 Activity 拉回前台（否则主循环暂停，HTTP 回包不派发）。

> 渠道登录（QuickSDK）是加密协议，**不可能仿冒**；伪造 native 回调是唯一可行路径。

### 3.4 客户端侧看到的结果

```
登录界面：1区 | 1 | 新                       ← server_list 生效
Client connect OK ！ IP: 127.0.0.1:12380
proto sent 12301, expect rev 12302           ← cs_version
proto rev 10014                              ← 心跳回包已进分发器（每 10 秒，稳定）
>>> proto sent 10001, expect rev 10002       ← cs_account_login（以前永远看不到）
>>> proto sent 10016, expect rev 10017       ← cs_rolename_check
>>> proto sent 10003, expect rev 10004       ← cs_account_create
>>> proto sent 15203, expect rev 15204       ← cs_trSpecial_select
>>> proto sent 10182, expect rev 10183       ← cs_role_select_ger
```

服务端侧（`tools/byte_proxy.py` 逐字节确证，2026-10-26 22:28）：

```
#3 C->S  17B  00 0c 00 30 0d 00 05 "9.7.1" | 00 05 00 27 1d     ← 版本+首心跳同段
#3 S->C  10B  00 00 00 0a 00 30 0e 01 00 32                     ← 新帧头，客户端接受
#3 S->C  11B  00 00 00 0b 00 27 1e <u32 服务器时间>              ← 心跳回包必须带时间
#3 C->S 158B  00 9e 00 27 11 ...                                ← cs_account_login
#3 S->C  94B  00 00 00 5e 00 27 12 ...                          ← sc_account_login
...
#9 C->S   7B  00 07 00 27 c6 13 9c                              ← cs_role_select_ger(type 5020)
#9 S->C   8B  00 00 00 08 00 27 c7 01                           ← u8 1，客户端接受并进加载
```

---

## 4. 已解决的卡点 + 当前卡点

### 4.1 已解决：「版本回包不被分发」—— 回包帧头用错了

**根因（字节级）**：客户端 recv 线程把前 4 字节读成 `u32 BE 总长`：

```
112a7b4: recv(fd, buf, 4, 0)
112a8b4: w26 = (b0<<24)|(b1<<16)|(b2<<8)|b3     ; 总长
112a8dc: 再读 w26-4 字节
112a984: cmd = (buf[1]<<8)|buf[2]                ; buf[0] 是 kind
112a9a8: CCLog("proto rev %d", cmd)             ; 这行日志是 recv 线程打的
```

我们以前按发送侧布局回包，心跳回包 `00 05 00 27 1e` 被读成总长
`0x00050027 = 327719` → 日志 `error get 327719` → 帧永远进不了分发器。
换成 `[u32 总长][kind][cmd]` 后客户端立刻打 `proto rev 12302` 并发出 `cs_account_login`。

修复：`pkq::EncodeResponseFrame()`（`src/frame.cpp`），默认启用；
`PKQ_REPLY_FRAME=legacy` 可退回旧帧头。

### 4.2 同时修掉的两个真问题

| 问题 | 现象 | 修法 |
|---|---|---|
| 心跳回包缺 `u32 服务器时间` | 客户端刷 `No Heart Bit Recive:N`，10 秒一重连，最后弹「服务器断开」 | `OnAccountHeart` 回 `u32 time(nullptr)` |
| `tools/byte_proxy.py` 的 5 秒 recv 超时 | 连接空闲 >5 秒就被代理断开（心跳间隔 10 秒）→ 客户端看到 EOF → 表现为"服务器踢人" | 接完连接后 `settimeout(None)` |

### 4.2b 已解决：HTTP 登录回报缺 `accounttype` 字段

**现象**：点「进入游戏」后卡在 title/选服，logcat 报
`org.json.JSONException: No value for accounttype`。

**反编译依据**：`classes2.dex` → `SDKManager.toGetLoginRepost`（SDKManager.java:408）
调 `JSONObject.getString("accounttype")`，无 fallback，异常直接中断 SDK 回报流程。

**修法**：`src/http_gateway.cpp` `BuildLoginReply` 加 `"accounttype":"0"`；
self-test 同步更新。验证：修复后整份 logcat 该异常 **0 次**，登录 POST 200。

### 4.3 当前卡点：加载链的回包还不能让客户端完整跑完

角色创建完成后客户端进入资源加载，**一口气发 70+ 条命令**。桩回包（纯零字段）
会让几个 handler 在解析后解引用空对象，逐个崩：

| 崩溃点（tombstone 里的调用链）| 原因 | 处置 |
|---|---|---|
| `CCArray::lastObject()` ← `TK_ChatDataManager::sc_talk_recent_list` | 旧桩把 `u8 0 + 命令名` 塞进回包，`u16 count` 被读成字符串长度 18 | 桩改成**纯零字段** |
| `ItemManager::sendTheDataToArray` ← `sc_item_equip` | `out->WriteBytes()` 会**自动加 u16 长度前缀**，把 count 从 0 变成 2 | 改成逐字节 `WriteU8` |
| `TK_MailsOperator::sort()` ← `sc_hist_get_list` → `insertHist` | 邮件对象字段全零，排序时解引用空指针 | **不回包**（`World::ShouldAnswer`） |

修完后客户端能一路走完：

```
cs_role_info / cs_ger_info / cs_item_bag / cs_item_equip / cs_ger_pos_list /
cs_daily_get_list / cs_message_notice* / cs_mail_unread_num / cs_activity_get_list /
cs_hron_open_time / cs_hula_open_time / cs_nanm_open_time / cs_huarong_info /
… 0x3a9c … 0x4dbd      （约 70 条，全部应答成功，无崩溃）
loading index 0..14    （客户端加载表逐个就绪）
```

然后停住：只剩 10 秒一次的心跳，进程存活 30 分钟+。**下一个卡点**是
`loading index 14` 之后没有继续（客户端在等某个加载项），需要把加载链里
被静默丢弃/回零的命令按真实布局补齐。目前 **`0x2ced` 是唯一被静默丢弃的命令**，
可以作为第一个怀疑对象（它可能就是加载列表里的一项）。

### 关键地址（`libgame.so`，以 `objdump -T` 为准）

| 符号 | 地址 | 说明 |
|---|---|---|
| `SocketClient` recv 线程体 | `0x112ac98` | 外层循环；`recv` 返回 0/错误时 `shutdown+close` |
| `SocketClient` 收包函数 | `0x112a744` | 读 u32 总长 + body，解析 kind/cmd，构造 SocketResponse |
| `SocketClient::testResponse` | `0x112b838` | 按 proto 查注册表，找不到就丢弃 |
| `SocketClient::dispatchResponseCallbacks` | `0x112b0c4` | 主循环驱动 |
| `SerBuffer::Write(void*,u32)` | `0x11288e8` | 先写 `[u16 len]`，handler 里的 `SkipUINT16` 跳的就是它 |
| `SocketHeartBit::onServerMsgRecv` | `0x112b5a8` | 心跳：`Skip2+Skip1+cmd`，cmd=10014 时读 `u32 时间` |
| `TK_LayerFirstLogin::onServerMsgRecv` | `0x1d07d04` | 12302；`result==1 → cs_account_login()` |
| `TK_LayerFirstLogin::sc_account_login` | `0x1d07170` | 读 `u16 result`；1 → `TK_SceneRoleCreate` |
| `TK_SceneRoleCreate::sc_rolename_check` | `0x1e565dc` | 读 `u8`；1 → 自动 `cs_account_create` |
| `TK_SceneRoleCreate::sc_account_create` | `0x1e567ac` | 读 `u8`；1 → `cs_trSpecial_select` |
| `TK_SceneRoleCreate::sc_role_select_ger` | `0x1e56c94` | 读 `u8`；1 → `cs_role_info`+`cs_ger_info`+`cs_ger_pos_list` |
| `TK_LayerFirstLogin::http_cs_server_info` | `0x1d06430` | 发 `/select`；回包回调被清零，客户端不解析 |

### 已排除（不要再重复）

| 变量 | 试过 | 结果 |
|---|---|---|
| 回包载荷 | 空 / `u8 1` / `u8 1+u16 50` / 3~65 字节 | ✗（当时帧头就错了，这些试验全部无效）|
| 回包 flag | 0 / 1 | ✗ |
| 回包延迟 | 0 / 2.5s / 9s（全部） / 1.5s（仅心跳） | ✗ |
| 帧头 `[u8 kind][u16 len][u16 cmd]` | `PKQ_FRAME_KIND=1` | ✗（长度位放错位置）|
| 12302 注册 | 三处 `isAlive` 守卫 NOP | ✓ 注册成功（仍然要保留）|
| hook libc `recv`/`read` | — | 看不到帧：数据是 frida 错过的时间窗口 + 当时帧头本来就丢 |

---

## 5. 下一步（按成本排序）

0. **（当前最高优先级）查清 forge 之后客户端为何停在 QuickSDK `LoginActivity`**：
   2026-10-28 #24 续那一轮，`frida_forge_once` 报 `fire 1 -> ok`、
   `TK_SDKManager::getInstance` 返回有效指针，但焦点一直留在
   `com.quickgamesdk.activity.LoginActivity`，服务端新日志里**只有**
   `GET /pm/chn/NewRes/minres.json -> 200`，`cmd=` 计数为 0 ——
   客户端根本没建 TCP。`uiautomator dump` 对该界面返回
   `null root node`，拿不到按钮坐标，需要换手段（截图/触控事件日志/hook
   SDK 的登录成功回调）。
1. **重跑一轮真客户端，确认加载链尾部停在哪个画面**：上一轮跑完后客户端
   停在实验室选精灵场景不进主城，srv.log 显示 ~1027 条命令全部应答后只剩心跳；
   重点观察 `loading index` 日志停在几号。
2. **把加载链里回零/静默的命令转成真回包**：优先
   `0x3a9c` magicbook、`0x3b61` trSpecial_info、`0x4cf7`、`0x4cfd`、`0x4dbd`。
   已完成的参照 `0x28ab`（`World::OnGerPosList`）：**凡是客户端 `ReadUINT16`
   当 flag 用的命令，回 0 会让它提前 return，后续字段全越界**。
3. **给静默丢弃加开关**：现在 `World::ShouldAnswer()` 是硬编码列表；并发测试时可以改成
   环境变量 `PKQ_DROP_CMDS=0x2e7d,...`，方便一键回到“全回包”对照。
4. **`cs_trSpecial_info`(15201) / `cs_trSpecial_select`(15203) 补真回包**：初始精灵列表目前
   100% 是客户端本地表（`chooseger` + `general`），服务端没参与。
5. **把已跑通的那几条写成回归断言**：`vertical_slice.py` 已经盖了 `cs_version`/`cs_account_login`；
   把 `cs_rolename_check` / `cs_account_create` / `cs_role_select_ger` 也加进去（直接打命令，
   不用 UI）。

---

## 6. 工具清单（24 个，按用途）

**跑客户端 / 联调**

| 工具 | 用途 |
|---|---|
| `tools/patch_client.py` | 等长改写 `libgame.so` 里的后端 URL |
| `tools/patch_so.py` | 服地址 getter 补丁 + `cs_version` 守卫 NOP |
| `tools/patch_apk_asset.py` | 原地改 APK 内 STORED 资产（含 CRC 修复；⚠️ 不持久）|
| `tools/patch_platform_config.py` | 改渠道表（实测无效，Java 侧另判）|
| `tools/frida_forge_once.py` + `.js` | 伪造渠道登录回调 + 拉前台 |
| `tools/frida_proto_map.py` | dump 客户端完整 `proto → handler` 注册表（含注册者地址）|
| `tools/byte_proxy.py` | 双向字节日志代理（无需 root，联调必备）|
| `tools/capture_probe.py` | 多端口裸 TCP 抓包（hexdump + TLS SNI）|
| `tools/mock_http.py` | 文件驱动 HTTP 桩 + `.seq` 序列应答 |

**服务端 / 验证**

| 工具 | 用途 |
|---|---|
| `tools/vertical_slice.py` | 13 项二进制协议验收断言 |
| `tools/test_client.py` | 协议冒烟 |
| `tools/gen_stubs.py` | 从 `protocol.yaml` 生成 1,295 个 handler 桩 |
| `tools/refresh_responses.py` | 从 `artifacts/scdump.log` 重建响应字段（不需 Ghidra）|
| `tools/proto_to_yaml.py` | ProtoDump 输出 → `protocol.yaml` |

**素材 / 经济**

`assets_export.py`（PVR→PNG）、`economy_sim.py`、`upgrade_cost.py`

---

## 7. 踩过的坑（一次性列表）

| 坑 | 事实 |
|---|---|
| 模拟器 `-gpu host` | EGL 正常出帧但全屏黑（`GL error 0x501`），**必须** `swiftshader_indirect` |
| 改 `base.apk` | v1 签名失效 → **下次开机整包被系统删除**。只改 `lib/*.so` 才持久 |
| frida 17 | 移除了 Java bridge（`Java` undefined），**必须用 16.7.x** |
| frida 按名字 attach | 加固壳改了进程名，要 `adb shell pidof` 取 PID 后按 PID attach |
| frida-server 被回收 | 用主机侧 `nohup adb shell ... &` 托管，别在 adb shell 里 `&` |
| QuickSDK 登录框挡在前面 | 游戏主循环暂停 → `dispatchResponseCallbacks` 不跑，回包永不派发。**forge 之后必须把 `ProjectTK` 拉回前台** |
| `cs_account_heart` 回空 / `u8 0` | 客户端刷 `No Heart Bit Recive:N` 并重连，**必须回 `u32 服务器时间`** |
| `tools/byte_proxy.py` 的 5s 超时 | 空闲 5 秒就断连接，心跳间隔 10 秒 → 看起来像"服务器踢人"。已改 `settimeout(None)` |
| `proto rev %d` 日志来源 | 是 **recv 线程**（`0x112a9a8`）打的，不是 `testResponse`；看到它 = 切帧成功 |
| `error get N` | `N` 是客户端把响应前 4 字节读成 u32 总长的结果。`327719 = 0x00050027`，即旧帧头心跳包 |
| `/update_new` 缺 `type` | `atoi(nullptr)` → SIGSEGV（`onVersionHttpMsgRecv+284`）|
| `server %s` 日志 | 打印的是 `login_history`，不是服名（误导过很久）|
| 连续多次 forge | 客户端会 destroy 单例后崩，**每轮只能 forge 一次** |
| REA / Ghidra 符号 | 这个 ELF 的 dynsym 有别名/偏移陷阱，**以 objdump 的地址为准** |
| 模拟器重启后 | `adb root` 会重启 adbd，**`adb reverse` 全部丢失**，必需重新 `adb reverse tcp:{80,11010,12380}` |
| `vertical_slice.py` | 不是幂等的：同一个账号重复跑会因角色等级/金币变化而失败，**用新账号名** |
| `SerBuffer::WriteBytes()` | 会**自动加 `u16` 长度前缀**（客户端 `SerBuffer::Write` 的语义）。拼字节流时用它会把后续字段整体错位 2 字节；要原样追加就用 `WriteU8` 循环 |
| 客户端加载链 | 桩回包不是“安全零值”：`sc_talk_recent_list`/`sc_item_equip`/`sc_hist_get_list` 都会对零字段结果做非空解引用 → SIGSEGV。未实现的命令宁可**不回包**（`World::ShouldAnswer`）|
| 模拟器屏幕超时 | 默认很短，自动黑屏后 `input tap` 不会进入游戏 → 看起来像“点击无效”。先 `settings put system screen_off_timeout 1800000` |

---

## 8. 逆向成果摘要（仍然有效）

| 项 | 结论 |
|---|---|
| 帧格式 | **双向不同**：`C->S [u16 len][u8 flag][u16 cmd]`，`S->C [u32 len][u8 kind][u16 cmd]`，`cmd+1` 应答 —— **已真机逐字节验证** |
| 数据表加密 | `nibble_swap(b) ^ 0x1A`（解码）/ `^ 0xA1`（编码），1,033 张全部解出 |
| 纹理 | 无 PVRTC，全是 PVR v2 未压缩；按头部通道掩码解，**小端**；12,329 张可导 PNG |
| 协议契约 | 1,354 条命令，**81.5%** 同时有命令号与响应字段（`protocol.yaml`）|
| 客户端后端形态 | HTTP 登录（游戏口）+ 同端口二进制帧；账号服务 `:11010`、资源 CDN `:80` |
| 后端技术栈（外部证据） | 原服 Erlang/OTP 17；官网 PHP；客户端 Cocos2d-x |

数据表 `xx` 与协议细节见 `TABLE_INDEX.md` / `PROTOCOL_REAL.md`。

---

## 9. 关键设计决策（ADR）

| 决策 | 结论 | 出处 |
|---|---|---|
| 世界模型 | 单进程单世界 | `ARCHITECTURE.md` ADR-01 |
| 目标规模 | 100 CCU | ADR-02 |
| 网页端 | 先"能管"后"能玩" | ADR-03 |
| Lua | M0/M1 不引入 | ADR-04 |
| 存储 | SQLite (WAL) | `ARCHITECTURE.md` §5 |
| 战斗 | 服务端权威 + 种子 RNG 可重放 | `MVP.md` |
| 协议 | 不引 protobuf，自有二进制 | `ARCHITECTURE.md` §5 |
| 客户端联调 | 只改 `lib/*.so`，不重签 APK | 本文件 §3.2 |

---

## 10. 新会话开场白（可直接粘贴）

```
读 pkq/server/HANDOFF.md，先按 §2 构建并跑自检 + vertical_slice 确认基线（用新账号名），
再按 §3 把真客户端跑起来（模拟器 swiftshader、adb reverse、patch_so、frida forge、
role create 三个点击），然后按 §5 继续攻「加载场景回包布局不对导致客户端 SIGSEGV」
这个当前卡点。
细节和字节级证据在 CLIENT_HARNESS.md 和 NEXT_STEP.md。
```
