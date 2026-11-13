# 客户端联调环境（跑真 APK 来验证服务端）

> 目标：用**原版客户端**验证自建服务端，而不是靠猜协议。
> 本文件记录环境（模拟器、SO 补丁、frida、adb reverse）与抓包手法。
> **现状与下一步不在这里**：只看 `HANDOFF_NEXT.md` §1/§5/§8；
> 一键启动就是 `bash tools/m5_launch.sh`。下面 §0 的表格已于 2026-11-08 更新。

---

## 0. 结论摘要

| 项 | 状态 |
|---|---|
| APK 能在本机跑起来 | ✅ Android 12 / arm64 模拟器，软件渲染 |
| 客户端全部后端地址改指向本机 | ✅ 已实现，**不需要** hosts / iptables / 重签名 |
| 客户端发起真实网络请求并与本机交互 | ✅ 已抓到 `minres.json` 请求 |
| 走到游戏服 `:12380` 二进制协议 | ✅ 版本 / 心跳 / 登录 / 建号 / 选初始精灵 全部真机跑通 |
| 用 frida 伪造登录回调 | ✅ `frida_forge_once.py` 每轮一次，稳定 |
| **冷启动进主城** | ✅ 一条命令：`bash tools/m5_launch.sh`（见 §5.5） |
| 建号后能做的主流程 | ✅ 主城 / 副本+扫荡 / 世界BOSS / 邮件 / 商店 / 买体力 / 顶栏金币体力 |

**一句话**：渠道登录靠 frida 伪造回调绕过；二进制协议双向都已对齐（**两个方向帧头不同**，
见 §3.5）；加载场景由 `m5_launch.sh` 一次性装好——它把 `build/libgame_fix12.so`
打成本轮的 `build/libgame_fix28.so`（`--m6 --m6b --m10`）推给设备，再用 frida 挂
`TK_SceneLoading`。**SO 补丁清单见 `tools/patch_client_loading.py` 头部注释**
（每个 `--mN` 都有反编译依据和踩过的坑）。

---

## 1. 环境

```bash
export SDK=$HOME/android-sdk
export PATH="$SDK/platform-tools:$SDK/emulator:$SDK/cmdline-tools/latest/bin:$PATH"
export ANDROID_HOME=$SDK ANDROID_SDK_ROOT=$SDK
export JAVA_HOME=/opt/homebrew/opt/openjdk@21/libexec/openjdk.jdk/Contents/Home
```

组件（`sdkmanager` 装，走代理）：

```
platform-tools / emulator / system-images;android-31;google_apis;arm64-v8a
```

AVD：

```bash
echo no | avdmanager create avd -n pkq -k "system-images;android-31;google_apis;arm64-v8a" -d pixel_5
# ~/.android/avd/pkq.avd/config.ini
#   disk.dataPartition.size=8G   (APK 1.37GB，默认 800M 装不下)
#   hw.ramSize=3072
```

启动 —— **`-gpu` 必须是软件渲染**：

```bash
cd $SDK/emulator
nohup ./emulator -avd pkq -writable-system -no-snapshot -no-boot-anim \
      -gpu swiftshader_indirect > /tmp/pkq_emu.log 2>&1 &
```

> **踩坑**：默认 `-gpu host` 下 EGL 正常出帧（57fps），但 `glGetUniformLocation`
> 报 `GL error 0x501`，全屏纯黑、只有系统浮层可见。换 `swiftshader_indirect` 后
> 画面完全正常。这个现象会伪装成"游戏卡死"，实际是渲染层。

安装：

```bash
adb root && adb remount
adb install -r -t -g ~/pi-cwd/20261023/pkq/reverse/rxjlw_971_quickgame.apk
adb shell am start -n net.crimoon.pm.quickgame/com.crimoon.common.SplashActivity
```

包名 `net.crimoon.pm.quickgame`，启动 Activity 是 `com.crimoon.common.SplashActivity`
（`monkey -c LAUNCHER` 找不到，必须用 `cmd package resolve-activity` 问）。

---

## 2. 把客户端指向自建服

客户端把后端地址写成 **`.rodata` 里的明文字符串**，且原生库未加固（DEX 才加固）：

```
http://pmcheck.crimoon.net:11010/            账号/配置服务（server_list、reg_unify_*、notice）
http://pm101.crimoon.net:12380/              游戏服（二进制帧协议）
http://pmdownload.crimoon.net/pm/chn/        资源 CDN（NewRes/minres.json）
http://pmpay.crimoon.net                     支付
```

原服域名**已不解析**（停服），所以必须全部重定向。

### 2.1 方式 A：hosts（最省事，但拦不住硬编码/三方域名）

```bash
adb shell 'cat > /system/etc/hosts <<EOF
127.0.0.1 localhost
10.0.2.2 pmcheck.crimoon.net
10.0.2.2 pm101.crimoon.net
10.0.2.2 pmdownload.crimoon.net
EOF'
```

### 2.2 方式 B：iptables DNAT（能抓到全部流量，包括三方 SDK）

```bash
adb shell "iptables -t nat -F OUTPUT
iptables -t nat -A OUTPUT -p tcp --dport 12380 -j DNAT --to-destination 10.0.2.2:12380
iptables -t nat -A OUTPUT -p tcp --dport 11010 -j DNAT --to-destination 10.0.2.2:11010
iptables -t nat -A OUTPUT -p tcp --dport 80    -j DNAT --to-destination 10.0.2.2:18080
iptables -t nat -A OUTPUT -p tcp --dport 443   -j DNAT --to-destination 10.0.2.2:18443
iptables -t nat -A OUTPUT -p tcp -j DNAT --to-destination 10.0.2.2:19999"
```

注意规则顺序：**具体端口在前，兜底在后**（`-A` 顺序即匹配顺序）。

### 2.3 方式 C：改 APK（已实现，推荐）

`tools/patch_client.py` 把 `libgame.so` 里的 URL 做**等长原地替换**（替换串更短时补 NUL，
下一个字符串各自独立结尾，不会串），端口保持不变以便服务端按端口区分角色：

```bash
python3 tools/patch_client.py --host 10.0.2.2 --out build/libgame_patched.so
```

然后直接替换**已安装**的那份 `.so`（不必重签 APK）：

```bash
TARGET=$(adb shell pm path net.crimoon.pm.quickgame | tr -d '\r' | sed 's/^package://; s#/base.apk$##')/lib/arm64/libgame.so
adb push build/libgame_patched.so "$TARGET"
adb shell "chown system:system $TARGET; chmod 0644 $TARGET; restorecon $TARGET"
```

> Android 只在**安装时**校验签名，改已安装的 `lib/*.so` 不影响启动（实测通过）。

> ⚠️ **不要改 `base.apk`**：即使只改 STORED 资产并修好 CRC，v1 签名会失效，
> 系统在**下次开机**时把整个包删掉（实测：重启后 `pm path` 为空、进程变僵尸）。
> 要改 APK 内容必须重新签名；只想改地址就改 `lib/*.so`，它是独立文件，持久有效。

`tools/patch_apk_asset.py` 用于改 APK 内的 `assets/xml/*.xb`：这 1,033 张表是 **STORED**
（不压缩），可以原地改写 + 同步两处 CRC-32，同样不需要重签。
`tools/patch_platform_config.py` 用它改渠道表（见 §4）。

---

## 3. 实测启动链路（抓到的原文）

```
1) GET  http://10.0.2.2/pm/chn/NewRes/minres.json
        RANGE: bytes=0-
   -> 返回 `{}` 即可通过资源版本检查

2) 本地缓存：/storage/emulated/0/Android/data/<pkg>/files/data/res.json

3) log: Begin Sdk Login / unSkipLogin / TK_SDKManager onSdkLogin
   -> 弹出 QuickSDK「用户登录」（账号+密码 / 一键注册 / 手机一键登录）

4) 【关键】登录回调之后，游戏服 :12380 走的是 **HTTP GET**，参数直接拼在 `/` 后面：

   GET /&devid=<uniString>&version=<version>&qdevid=<qdevid>   HTTP/1.1
   Host: 10.0.2.2:12380
   Accept: */*

   实测抓到（用 frida 伪造账号后）：
   GET /&devid=pkqtest001&version=9.7.1&qdevid=fakedevid0001

   服务端 URL 模板 = `getLOGIN_SERVER_URL()` + `&devid=` + uni + `&version=` + ver + `&qdevid=` + devid
   （三个字面量分别在 .rodata 0x23ef720 / 0x23ef760 / 0x23ef770）

   响应体是 **JSON**，`onVersionHttpMsgRecv` 里读到的 key 只有三个：

     | key | 用法 |
     |---|---|
     | `type` | `Json::Value["type"].asCString()` -> `atoi`，日志 `updateType:%d` |
     | `version` | 版本串，交给 `compareVersion(std::string, std::string)` |
     | `"url"` | 字面量里**带引号**（`.rodata 0x23f2898`），说明是直接在原文里搜 `"url"` 取下载地址 |

   实测：`{"type":"0"}` 与 `{"type":"0","version":"9.7.1","url":""}` 都被接受（200），
   但**之后没有再发出任何请求**，游戏停在原地。说明要推进还缺字段（`type` 的取值语义
   未知，可能是 0=不更新 / 1=强制更新 …），或者它把服务器列表放在同一个回包里。

   出错时的提示串：`版本检测连接超时，检查网路` / `couldn't connect to the account server.`

5) 客户端内置、尚未触发的接口（静态提取）：

   server_list?srctype=%d&version=%s              (check 服 :11010)
   reg_unify_android?accid=…&valid_time=…&ticket=…&new_account=…&new_password=…
   check_unify_account?accid=…&valid_time=…&ticket=…
   loginquick?uid=…   select?accid=…   notice?type=1|2|4   privacy_policy?accid=…
```

### 3.0 登录回包契约（静态确认 + 实测 200 送达）

登录请求由 `TK_LayerFirstLogin::onLoginWithPath` 自己发出（它内部的
`CCLog("post:%s")` 在 `0x1d042f0`），并把回调登记为
`TK_LayerFirstLogin::onHttpMsgRecv`（`0x1d08dc0`，GOT `0x2c0d7f0` 里存的就是它）。

`onHttpMsgRecv` 只有 33 条指令，逻辑是：

```
log("received server list response!")
if (response->code != 200)  -> 报错 "couldn't connect to the account server." -> cs_http_notice_request()
else                        -> 跳到 0x1d0872c（sendMainVersionCheck 内联块）
```

`0x1d0872c` 那段才是真正的解析器，它做：

```
Json::Reader::parse(body)
  value["result"].asInt()          // 成败
  value["accid"].asString()
  value["uid"]
  value["valid_time"]
  TK_ServerList::initList(value, bool)      // 服务器列表（内部读 "age"，日志 "server %s"）
  -> log("go to : TK_SceneServerList!\n")
  -> TK_LayerFirstLogin::onLoginSuccess()
  -> new SocketClient   (日志 "socket is new" / "socket is old")
```

所以回包至少要是：

```json
{"result": 0, "accid": "pkqtest001", "uid": "pkqtest001", "valid_time": 1999999999}
```

一旦被接受，客户端会进 `TK_SceneServerList` 并**新建 SocketClient 去连 :12380 的二进制协议**
——那就是我们还没抓到的最后一块。

登录成功后的后续接口（同一函数里硬编码）：

```
check_unify_account?accid=<accid>&valid_time=<%ld>&ticket=<ticket>     （在 sendISBindCheck 里）
privacy_policy?accid=<accid>&opt_type=1                                （sendPrivacyPolicyGet）
```

### 3.0.1 frida 伪造登录的可靠性问题

伪造能稳定发出请求，但**回包回调的派发对时机敏感**：观测窗口只有 8~12 秒时经常
`handler hits: 0`，把窗口放到 60~75 秒才偶尔能看到 `onHttpMsgRecv` 命中一次。
另外 `Java.perform` 里那套 trigger 在加固环境下时好时坏（偶尔 `illegal instruction`
或直接不触发）。稳定做法尚未找到——若继续这条线，建议改成「patch 一段代码让它自己调
`TK_SDKManager::login`」，而不是依赖运行时注入。

### 3.1 关键符号（libgame.so）

```
TK_LayerFirstLogin::onLoginWithPath(char const*, char const*)   0x1d040f0   "已登录"的 native 入口
TK_LayerFirstLogin::cs_version()                                0x1d0678c
TK_LayerFirstLogin::onVersionHttpMsgRecv(CCNode*, CCHttpResponse*) 0x1d0990c
TK_LayerFirstLogin::cs_http_getServerList()                     0x1d02814
TK_LayerFirstLogin::onAppHttpMsgRecv / onGuestHttpMsgRecv       HTTP 回调
TK_LayerFirstLogin::onGusetLoginClicked / onClickInputAccountGuest   游客登录入口
TK_LayerFirstLogin::compareVersion(std::string, std::string)    0x1d09628
TK_SDKManager::goLogin()                                        0x1161e94
TK_SDKManager::login(cocos2d::CCArray*)                         0x116161c   Java 回调进来 (path, uid)
OCandCppHelper::getUniString()  -> const char*                  0x111f690   JNI 取值
OCandCppHelper::getQDevid()     -> const char*                  0x111f820   JNI 取值
```

> 注意：把上面这些 `TK_LayerFirstLogin::*` 都挂上钩子后，实测**都没有被调用**，
> 但版本请求确实发出去了 —— 说明这条请求不是 `cs_version()` 发的，
> 下一个会话应当改用 `CCHttpClient::send` 做统一拦截，而不是逐个猜函数。

## 3.5 服务端 → 客户端的帧头（真机确证，与请求方向不同）

```
客户端 → 服务端：[u16 BE 总长][u8 flag][u16 BE cmd][payload]   总长含自身 2 字节
服务端 → 客户端：[u32 BE 总长][u8 kind][u16 BE cmd][payload]   总长含自身 4 字节
```

依据：recv 线程体 `0x112ac98` → 读帧函数 `0x112a744`（反编译原文见
`../reverse/work/FRAME_FORMAT.md` §7）。要点：

- 前 4 字节按 **u32 BE** 读成总长，再读 `总长-4` 字节（分 1024 分段）；
- `body[0]` = kind（`0` 明文 / `1` zlib），`body[1..2]` = cmd；
- `SerBuffer::Write` 会加 `[u16 len]` 前缀，所以 handler 里是
  `SkipUINT16 → SkipUINT8 → ReadUINT16(cmd) → 字段…`；
- 客户端打 `proto rev <cmd>` 就说明切帧成功（这行日志来自 recv 线程，不是 `testResponse`）。

两个真机结论：

| 项 | 结论 |
|---|---|
| `cs_version` 回包 | `u8 result(=1)` + `u16 等级上限` |
| `cs_account_heart` 回包 | **`u32 服务器时间`**（为 0 会刷 `server time < 0` 并丢心跳计数）|

> ⚠️ `tools/byte_proxy.py` 的 `create_connection(timeout=5)` **超时会跟着 socket 走**：
> 空闲超过 5 秒就 `timed out` 并关读半边，客户端收到 EOF，看起来像"服务器踢人"。
> 心跳间隔 10 秒 ⇒ 旧代理版本会让每个会话必定在第二次心跳前断掉。
> 现已改为接完后 `settimeout(None)`，并在断开时打印 `C->S eof` / `S->C eof` 以区分方向。

---

## 4. 卡点：渠道登录（历史记录，已用 frida 伪造回调绕过）

### 4.1 渠道由表决定

`assets/xml/platform_config.xb`（`nibble_swap ^ 0xA1` / 解码 `nibble_swap ^ 0x1A`）是
「包名 → 账号类型」映射表：

```
82  ACCOUNT_TYPE_QUICK   100  net.crimoon.pm.quickgame   1 1 1
1   ACCOUNT_TYPE_NORMAL    1  (空)                        0 1 0     ← 官方自有账号
```

`tools/patch_platform_config.py` 把包名从 QUICK 行搬到 NORMAL 行（一增一减，字节数不变），
再用 `patch_apk_asset.py` 写回 APK。**实测**：改完仍然是 `Begin Sdk Login` → QuickSDK，
说明账号类型不是唯一开关（Java 侧 `getChannelID()` 另有判断）。

### 4.2 native 侧的登录回调

```
TK_SDKManager::goLogin()            JNI 调用 Java，弹渠道登录
TK_SDKManager::login(CCArray*)      Java 回调进来：(path, uid)
  └─ TK_LayerFirstLogin::onLoginWithPath(path, uid)     ← 真正的"已登录"入口
       └─ OCandCppHelper::getUniString()
            └─ CCUserDefault::getStringForKey()
                 └─ getStringForKeyJNI() → JNI FindClass("org/cocos2dx/lib/Cocos2dxHelper")
```

用 frida 手工构造 `CCArray([path, uid])` 调 `TK_SDKManager::login`，
参数**正确送达**（hook 到 `onLoginWithPath(path='', uid='pkqtest001')`），
但接下来必然 abort：

```
JNI DETECTED ERROR IN APPLICATION: java_class == null
  in call to GetStaticMethodID
TK_LayerFirstLogin::onLoginWithPath+168
```

### 4.3 为什么 `FindClass` 一定失败

ART 的 `JNIEnv->FindClass` 用**当前 Java 方法**的 ClassLoader；从 frida 线程 / 普通 native
调用进来只有 boot loader，找不到 app 类。

试过且**无效**的绕法：

| 尝试 | 结果 |
|---|---|
| `Java.perform(...)` 里调 | 仍然 `ClassNotFoundException` |
| `Java.scheduleOnMainThread(...)` | 同上 |
| hook `android.os.Handler.dispatchMessage` 在其实现里调 | 同上（framework 类 → boot loader） |
| hook `com.crimoon.common.CommonSdkManager.getSrcType`（app 类帧）里调 | 仍然 `java_class == null` |
| 调 Java `CommonSdkManager.login(uid, token)` | 不报错，但没走到 native 回调 |
| 调 Java native `SDKManager.toGetLoginRepost(uid)` | 不报错，但没走到 native 回调 |
| 强制 `NSGameHelper::getSrcType()` 返回 0 | 仍走 `Begin Sdk Login` |
| 补丁 `getStringForKeyJNI` 直接返回空串 | 启动即 SIGSEGV（`JavaCppHelper::getMem`，调用方只清零 8/24 字节）|
| **frida `Interceptor.replace` 换掉 `getUniString`/`getQDevid`** | ✅ **成功**，登录回调跑通并发出了真实请求 |

加固包把真实类放在自定义 `DexClassLoader` 里，`Cocos2dxHelper` 与业务类不同源，
所以即使拿到 app 类的帧也解析不到目标类。

---

## 5. 工具

| 工具 | 用途 |
|---|---|
| `tools/capture_probe.py` | 多端口裸 TCP 抓包（hexdump + TLS SNI），看客户端到底发什么 |
| `tools/mock_http.py` | 文件驱动的 HTTP 桩：`--root data/client_http`，把 fixture 放进去即应答 |
| `tools/patch_client.py` | 等长改写 `libgame.so` 的后端 URL |
| `tools/patch_apk_asset.py` | 原地改写 APK 内 STORED 资产（含 CRC 修复），无需重签 |
| `tools/patch_platform_config.py` | 改渠道表（包名 → 账号类型） |
| `tools/patch_so.py` | 小而精确的 arm64 代码补丁（符号 + 偏移 + 字节） |
| `tools/frida_forge_login.py` | 在进程内伪造渠道登录回调（走到 `onLoginWithPath`） |
| `tools/frida_overlay_probe.py` | **在运行中的进程里造 UI**（建 label / 挂到 running scene / 读回验证 / 拆掉），见 §8 |

frida：

```bash
python3 -m venv /tmp/pkq-venv && /tmp/pkq-venv/bin/pip install "frida==16.7.19" "frida-tools==13.7.0"
# server: https://github.com/frida/frida/releases/download/16.7.19/frida-server-16.7.19-android-arm64.xz
adb push frida-server /data/local/tmp/ && adb shell chmod 755 /data/local/tmp/frida-server
nohup adb shell /data/local/tmp/frida-server > /tmp/pkq_fs.log 2>&1 &
```

> frida 必须用 **16.x**：17.x 把 Java bridge 从 agent 运行时里挪走了（`typeof Java === "undefined"`）。
> 另外 `frida.get_device(...).attach(名字)` 查不到本进程（加固壳改了进程名），要用 `adb shell pidof` 取 PID 后按 PID attach。

---

## 6. 复现一轮

```bash
export PATH="$HOME/android-sdk/platform-tools:$HOME/android-sdk/emulator:$PATH"

# 1) 服务端（12381）+ 逐字节代理（12380），客户端连 12380
cd ~/pi-cwd/20261023/pkq/server
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build -j
nohup ./build/pkq-server --port 12381 --http-ports 80,11010 --advertise-ip 127.0.0.1 \
      --db data/pkq.db > /tmp/pkq_srv.log 2>&1 &
nohup python3 tools/byte_proxy.py --listen 12380 --target 12381 \
      > /tmp/pkq_proxy.log 2>&1 &

# 2) 打补丁并装进设备（只需做一次；重装 APK 后要重做）
python3 tools/patch_client.py --host 127.0.0.1 --out build/libgame_patched.so
python3 tools/patch_so.py --host 127.0.0.1 --port 12380 --out build/libgame_local.so --push

# 3) 启动 → 进游戏 → forge → 选服 → 建号 → 选初始精灵
adb shell am force-stop net.crimoon.pm.quickgame
adb shell am start -n net.crimoon.pm.quickgame/com.crimoon.common.SplashActivity
sleep 40; adb shell input tap 562 1917        # 标题界面「进入游戏」
sleep 4
/tmp/pkq-venv/bin/python tools/frida_forge_once.py --refire 0 --settle 4
sleep 2; adb shell input tap 539 1917         # 选服界面「进入游戏」
sleep 10; adb shell input tap 537 2070        # 「创建角色」→ cs_rolename_check
sleep 5; adb shell input tap 486 971          # 左上初始精灵 → 详情页
sleep 3; adb shell input tap 538 2106         # 「确定」→ cs_role_select_ger

# 4) 对拍
tail -40 /tmp/pkq_srv.log
tail -40 /tmp/pkq_proxy.log       # 逐字节，含 EOF 方向
adb logcat -d | grep cocos2d-x    # proto sent / proto rev
```

---

## 7. 走下去的选项

| 方向 | 说明 | 难度 |
|---|---|---|
| A. 继续破登录 | 需要让 native 登录闭包在"有 app ClassLoader 的 Java 帧"里执行。可行路径：找到**真正**触发 `TK_SDKManager::login` 的 Java 入口（把 Java 层 dump 出来看 `SDKManager` 如何拼 CCArray），从那条路伪造 | 中高，需解包 DEX 或用 frida 细读 Java 层 |
| B. 绕过登录 | 补丁 `TK_LayerFirstLogin::onLoginWithPath` 的调用点，直接跳到"发 `server_list` 请求"的那段；等于自己重写这一小段原生逻辑 | 高 |
| C. 放弃真机联调 | 用已抓到的真实请求形态继续完善服务端 + 自研 Web 客户端验证玩法 | 低 |
| D. 找官方渠道包 | 官方/其它渠道包走天象自有账号（`ACCOUNT_TYPE_NORMAL`），不经 QuickSDK，本机可直接对接 | 需要资源（现有两个残包是下载失败的 HTML） |

> 现有两个 `qubapikaqiu_*.apk` 只有 199KB / 393KB，是下载失败的 HTML，不是 APK。

---

## 8. 运行时自建 UI（我们自己的面板）

**结论：可以在活着的客户端里造 cocos2d 节点并渲染出来。** 这是"不再靠找像素"
的前提——以后验证一个面板不必先冷启动、再猜坐标、再发现那个入口是死按钮。

判据（2026-11-12，`tools/frida_overlay_probe.py`，全绿）：

```
mode         create
ok           True
requested    开发面板 1354 条命令
seen         开发面板 1354 条命令        # 从场景树读回来的，不是留着的指针
same_object  True
design       [640, 1222.5185546875]
at           [320, 900]
```

截图上 `开发面板 1354 条命令` 就压在星空上；拆除（`--remove`）后画面恢复原样、
进程 pid 不变。

### 8.1 三个必须知道的结论

1. **必须在游戏自己的 GL 线程上、且必须在 `Interceptor.onEnter` 里同步执行。**
   `CCLabelTTF::create` 走 JNI 到 Java 的光栅化器，Frida 自建线程调 `FindClass`
   用的是 boot classpath，于是抛
   `java.lang.ClassNotFoundException: org.cocos2dx.lib.Cocos2dxBitmap` →
   `__cxa_abort`（Frida 会把 SIGABRT 吃掉，JS 侧只看到 `Error: abort was called`）。
   两条**都不行**的写法：
   - 脚本顶层直接调 → 上面那个 abort；
   - `onEnter` 里用 `setImmediate(...)` → `setImmediate` 会跳回 Frida 的 JS 线程，
     abort 一模一样。`onEnter` 的回调体本身已经在那条 GL 线程上了，活必须干在里面。

2. **中文能渲染，用客户端自带的字体。** 字体名直接写 `hyxzyj.ttf`
   （`assets/fonts/hyxzyj.ttf`，3.7 MB，客户端自己配好的搜索路径就有）。
   `Helvetica` 之类系统字体名在 Android 这条路上不可靠，别用。

3. **拆我们自己加的节点是安全的**，和 §8（`HANDOFF_NEXT.md`）里"别用 frida 拆游戏
   节点、`removeFromParent` 之后黑屏"不冲突：那条说的是拆客户端自己建好的面板。
   `getChildByTag` + `removeChild(...,1)` 连拆 3 个自建 label，进程存活、树上干净。

### 8.2 符号表（arm64，`base + offset`）

`artifacts/allsyms.txt` 与 `reverse/work/symbols_demangled.txt` 是同一份
91,993 条 `llvm-nm -D` 导出的两种写法（一份带地址+修饰名，一份 demangle），
**行号一一对应**，所以"按 demangled 名查行号 → 回 allsyms 拿地址"是最快的查法：

```python
d   = open('artifacts/allsyms.txt').read().splitlines()
dem = open('../reverse/work/symbols_demangled.txt').read().splitlines()
idx = {l: i for i, l in enumerate(dem)}
print(d[idx['cocos2d::CCLabelTTF::create(char const*, char const*, float)']])
```

| 符号 | 偏移 |
|---|---|
| `cocos2d::CCDirector::sharedDirector()` | `0x1f35100`（running scene 在 `+0xb0`） |
| `cocos2d::CCDirector::drawScene()` | `0x1f36748`（GL 线程 hook 点） |
| `cocos2d::CCLabelTTF::create(const char*, const char*, float)` | `0x1f4b180` |
| `cocos2d::CCNode::addChild(CCNode*, int z, int tag)` | `0x1f2b9dc` |
| `cocos2d::CCNode::setPosition(float, float)` | `0x1f2b404` |
| `cocos2d::CCNode::getChildByTag(int)` | `0x1f2b6cc` |
| `cocos2d::CCNode::removeChild(CCNode*, bool)` | `0x1f2b918` |
| `cocos2d::CCLabelTTF::getString()` | `0x1f48c34` |
| `cocos2d::CCEGLView::sharedOpenGLView()` | `0x1f6eae4`（designRes `+0x18/+0x1c` = 640×1222.5） |

### 8.3 两个 Frida 16.x 的坑

- `bool` 形参要传 **`0/1`**，传 `true` 会抛 `expected an integer`。
- 同一个 tag 会被多次运行叠加：`getChildByTag` 只返回第一个命中，所以拆除要
  `while` 循环 drain，别指望一次 `removeChild`。

### 8.4 光环浮层会盖住我们（而不是被我们盖住）

`光珠助手` 是 Android `SYSTEM_ALERT_WINDOW` 视图，**合成在所有 cocos2d 内容之上**，
而且吃触摸。所以自建面板要避开屏幕中部：design `y≈900`（顶栏下方那片星空）不会被
它盖住；`y=611`（正中）会被"速度面板"整块压住。同一层还会挡住 `input tap`。

---

## 9. 开发者面板（批 -1 交付）

`tools/frida_dev_panel.py` —— 在活着的客户端里造一块**能点、能滚、能发协议、能显示回包**
的面板。这是 `PLAN_B.md` 批 -1 的交付物，也是批 4 自建模块的前置。

```bash
~/pkq-venv/bin/python -u tools/frida_dev_panel.py            # 建面板
~/pkq-venv/bin/python -u tools/frida_dev_panel.py \
    --tap "210,1070 320,1070 430,1070" --assert-taps 2c9c,4e87,2d59
~/pkq-venv/bin/python -u tools/frida_dev_panel.py --remove    # 拆掉
```

`--tap` 收**设计坐标**（640×1222.5），工具自己换算成设备坐标；拆掉后客户端不留痕。

### 9.1 面板长什么样

标题 + `[ mail ]` `[ task ]` `[ dex ]` 三个命令键 + `[ up ]` `[ down ]` 翻页 + 6 行输出。
输出行显示 `> 0xNNNN sent` 和 `<0xNNNN name 32B <hex> [<大端 u16 序列>]`。

实测（2026-11-12，客户端在精灵详情页）：

```
> 0x2c9c sent
<0x2c9d mail_unread 7B 00 05 04 00 00 00 00  [5,1024,0]>
> 0x4e87 sent
<0x4e88 task_info 32B 00 00 00 4c 00 00 9c 53 ...  [0,76,0,40019,512,0,0,156]>
> 0x2d59 sent
<0x2d5a pokedex_info 32B 00 53 00 00 04 4d ...  [83,0,1101,0,0,1,0,4]>
assert      sent=3 replies=3 want>=3 -> PASS
```

数值和已知数据对得上：收集任务 **83** 条、每日任务 **76** 条、任务 id **40019** ——
和 `M17_POKEDEX.md` / `M16_TASK.md` 里记的一致。**所以这条链路（自拼帧 → 服务端 →
回包 peek → 上屏）是真的通了，不是画了个空壳。**

### 9.2 五个坑（每个都让这一版失败过一次）

1. **节点构造必须在 `Interceptor.onEnter` 里同步做**（§8.1 已经写过）。`setImmediate`
   同样会 abort。
2. **可点击不需要 C++ 成员函数指针**：用 `CCMenuItemLabel::create(label, NULL, NULL)`
   建项（`activate()` 内部因为 listener 为 NULL 什么也不做），再 hook
   `CCMenuItem::activate()`，拿 `this.context.x0` 和我们保存的 item 指针比。命中就跑我们的 JS。
3. **`CCMenu` 不能嵌在普通 `CCNode` 里**：面板画得出来，但**每一次点击都被忽略**
   （`onEnter` 的触摸代理注册没有级联到子节点）。菜单必须**直接挂到 running scene**
   上、用绝对设计坐标。这一条是本轮最大的时间黑洞。
4. **同优先级的另一个 `CCMenu` 会抢触摸**：上一轮测试留下的一个菜单项（tag 不同但
   位置重叠）把我们的点击全吃了，表现为"面板在、点了没反应"。自建 UI 必须**自净**，
   而且调试时先确认屏幕上没有别的遗留项。
5. **发包要自己拼**，不要调管理器的 `cs_*`：那些管理器大多没有导出 `getInstance()`。
   帧布局从反编译读（`reverse/code/readable/TK_GerManager/cs_ger_intelligence_up_preview.c`
   就是模板）：`operator new(0x40)` → `CCObject::CCObject` → vtable 写
   `base + 0x28f78b0` → `req+0x18` 放 SerBuffer → `req+0x20` 放期望应答 cmd →
   `WriteBegin/WriteUINT8(0)/WriteUINT16(cmd)/WriteEnd` → `SocketClient::Send` →
   走 vtable+0x18 `release`。注意 Ghidra 地址 `0x29f78b0` 含 imageBase `0x100000`，
   运行时偏移是 **`0x28f78b0`**。

### 9.3 回包怎么读（不用懂 handler）

`SerBuffer` 的字段从 `SerBuffer::ReadUINT16` 的实现反推出来：`+0x08` = 数据起点、
`+0x10` = 数据终点、`+0x20` = u32 读位置（它用 `end - start - pos` 算剩余）。
所以在 handler **入口**（此时 dispatcher 刚消费掉 cmd）peek 到的就是 payload，
且是**破坏性读取之前**。另外：**线路整数是大端**，客户端读完统一 `SwapInt16/32`。

### 9.4 现在能做什么 / 不能做什么

能：任意命令（`fire(cmd, reply)` 也通过 RPC 暴露）、翻页、显示原始字节 + 大端解码。

还不能：树形结构展开（`TK_ZItemAttribute::Read` 这类嵌套 parser 不自动展开）、
输入框、以及**在客户端冷启动后自动重装**（面板随进程走，脚本一卸载钩子就没了，
所以一次会话里要连着用）。面板没有游戏内入口——它靠 frida 注入，这是设计选择。

---

## 10. 出帧探针（`tools/frida_send_probe.py`）

回答"这一下点击发了哪条命令、谁发的"。hook `SocketClient::Send`，解析 `SocketRequest`
里的 SerBuffer，顺手记调用者。

```bash
~/pkq-venv/bin/python -u tools/frida_send_probe.py --seconds 30
# 然后去点按钮；每帧一行
```

输出的样子：

```
#1  cmd=0x271d reply=0x271e len=5
    caller: PM_CostMapManager::loadConfig()+0x34
```

（`0x271d` 是心跳，`reply` 是从 `SocketRequest+0x20` 读的期望应答。）

### 10.1 三个必须记住的点

1. **出帧帧头是 `[u16 BE 总长][u8 flag][u16 BE cmd][payload]`**，5 字节。
   这和 `include/pkq/frame.hpp` 里服务端一直用的布局一致——**但本探针第一版把它写成了
   `[u8 mode][u16 cmd]`，于是 cmd 读错位、`pos<3` 把每一帧都丢掉，表现为"探针完全没反应"**。
   对着心跳帧 `00 05 00 27 1d` 才看清：len=5、flag=0、cmd=0x271d。
   （回程帧头不同：`[u32 BE 总长][u8 kind][u16 cmd]`。）
2. **`SerBuffer` 的已写字节是 `[+0x08, +0x10)`，不是 `[start, start+pos)`。**
   `+0x20` 是**读**位置，而请求构造方从来不读自己的 buffer，所以它一直是 0；用
   `pos` 当长度会得到 0。
3. **调用者用 `this.returnAddress`，不要用栈回溯。** 直接调用 `Send` 的都是 `cs_*`
   构造器，而 `cs_*` 全部有导出符号，nearest-lower 正好命中。`Thread.backtrace(...,
   FUZZY)` 在这里没用：多数帧落在没有导出符号的区域，会解析成
   `stopEffectJNI+0x2f958` 这种"最近符号 + 巨大偏移"的假结果。

### 10.2 已知不可靠

`caller` 一栏只对**直接调 `Send` 的导出函数**可靠。心跳帧解析出的
`PM_CostMapManager::loadConfig()+0x34` 就不太可能是真的发送者（更像最近符号），
所以看到陌生的 `+0xNN` 偏移时先怀疑符号化，不要当成结论。

---

## 11. 进化 tab 的发包条件（**已收口：就是 `0x28B8`**）

2026-11-12 实测，客户端在**精灵成长面板**（`队伍 → 精灵 → 属性/升级/进化/资质`）：

- 切到「进化」tab、连点「进化」按钮、「素材 +」按钮 —— **一帧都不发**
  （30 秒窗口内只有 3 个心跳 `0x271d`）。
- 当时结论写成「等材料够了再抓包」。**那一步不用做了**：反编译把链条直接给全。

```
tab「进化」(397,1300)
  → PM_LayerFormationMain::onEvoClick @0x163806c   *(this+0x1d8) = 7
  → PM_LayerFormationMain::RefreshCurrentLayer @0x1636680 case 7:
        PM_NodeGerRankUpNewPanel::create(gerUID, cardNode, delegate)
  → PM_NodeGerRankUpNewPanel::onCommit @0x1b4e804
        材料数组 (this+0x288) 为空 → return（不发包）
        否则 → TK_GerManager::cs_ger_up_rank(uid, 材料[0])     ← 0x28b8
```

真机复核（2026-11-12，点 `(397,1300)` 后按场景树打类名）：
`PM_NodeGerRankUpNewPanel` + `PM_NodeGerRankUpInfo`。所以下面那张「已排除」表里
的第一个类**正是**这个 tab 的面板——这个客户端把「进化」和「升星」放在同一个面板里
（`sc_ger_up_rank` 成功且品质是 9/0x13/0x18/0x1d 时播的动画就叫 `"evolution"`）。
`cs_ger_up_rank` 已在批 0 实现（`M18_GROWTH.md` §4.1），所以本 tab **不需要新命令**；
不给精灵就发不出包，是因为材料数组为空。

其它被排除的类（仍然成立，省一次重复劳动）：

| 类 | 排除理由 |
|---|---|
| `TK_LayerGerCommand::onResetWnd` | 只处理 `layerGerType` 0x15（队伍页）/0x16（装备页），其余打 `init unkown sublayer type` |
| `PM_LayerGerGrowMain` | 菜单选择器只有 `onAttrClick` / `onClosedClicked`，是**属性**子页 |
| `PM_LayerUniqueGerEvolve` / `PM_LayerLifeEvolution` / `PM_NirvanaRoleMainLayer` | 分别是独特精灵进化、祝福生命进化、涅槃合成，不是这个 tab |

同理，「资质」tab 的确认按钮是 `cs_ger_up_intelligence` 0x2900，它也要三样东西
（目标精灵 + 副宠 + 经验道具）——不给就同样发不出包；那一刀的取值规则、帧布局和
真机读数在 `M18_GROWTH.md` §4.2。

### 11.1 用 frida 直接发一条 "点击才会发" 的命令

面板要材料才发包时，不必去凑材料：在 GL 线程里直接调 `cs_*` 构造函数即可
（`frida` 顶层 / `setImmediate` 里调会 fault，见 §9）。本轮用过的模板：

```js
const base = Process.getModuleByName('libgame.so').base;
const drawScene = base.add(0x2036748 - 0x100000);      // Ghidra vaddr 减 imageBase
const getInstance = new NativeFunction(base.add(0x1fa4df0 - 0x100000), 'pointer', []);
const send = new NativeFunction(base.add(0x1fa31d0 - 0x100000), 'void',
                                ['pointer', 'uint64', 'uint64', 'uint']);
let done = false;
Interceptor.attach(drawScene, {
  onEnter() { if (done) return; done = true; send(getInstance(), uint64(1), uint64(50), 20328); }
});
```

**地址换算的坑**：`artifacts/allsyms.txt` / `reverse/code/index.jsonl` 里是 Ghidra 的
`imageBase 0x100000 + st_value`，frida 要 `base.add(vaddr - 0x100000)`。写成
`base.add(0x1fa4df0)` 会落到别的函数上，症状是 `Error: access violation accessing 0x1`
（本轮先踩了一次，浪费两轮探针）。

---

## 10. 模块宿主（批 4 前置，`tools/frida_module_host.py`）

§9 的面板证明了「能画、能点、能发帧、能上屏」，但每个命令都写死在 JS 里。宿主把它变成
**数据驱动**：一个自建模块 = `tools/modules/<name>.json`，宿主代码不动。

```bash
~/pkq-venv/bin/python -u tools/frida_module_host.py --module mail
~/pkq-venv/bin/python -u tools/frida_module_host.py --module home --press info \
    --expect home_info --screenshot /tmp/home.png
~/pkq-venv/bin/python -u tools/frida_module_host.py --remove
```

`--fire cmd:reply[:payload]` 可以不用按钮直接发一帧（十六进制，payload 是裸字节，
例如 `--fire 5143:5144:00000006`），用来试还没做成按钮的命令。

`--press` 收的是**按钮上写的字**（`[ info ]` → `info`，`entry` 是浮动入口键），不是坐标：
宿主把每个按钮的设计坐标从 JS 里读回来（`state().places`），自己换算设备坐标再 `input tap`。
`--expect` 断言日志里出现过哪些回包名。

### 10.1 模块规格

```json
{
  "name": "home",
  "title": "PKQ MODULE: HOME",
  "entry": "[HOME]",
  "buttons": [{"label": "[ info ]", "cmd": "5141", "reply": "5142", "payload": ""}],
  "replies": [{"cmd": "5142", "name": "home_info", "handler": "12f5378",
               "decode": [{"t": "u8", "k": "stage"}, {"t": "u16", "k": "id"},
                          {"t": "u32", "k": "level"}]}]
}
```

- `cmd` / `reply`：十六进制命令号；`payload` 是**十六进制字节串**（逐字节 `WriteU8`，
  因为线路是大端，字节串是最通用的写法，u32 写成两个 u16、字符串自己补 u16 长度前缀）。
- `replies[].handler`：客户端处理函数的 runtime offset（= Ghidra vaddr − 0x100000），
  宿主在那儿 `Interceptor.attach` 后 peek 出 `this.context.x1` 的 payload。
  没有 `decode` 时按大端 `u16` 打一串数字（`[5,1024,0]`），够用来对长度和首字段。
- `decode` 是一个游标：`u8/u16/u32/string`（`k` 是字段名）、`skip`、`repeat`（`count`
  可以是字段名或字面量，`fields` 递归）。比字段序更省事，也比裸 hex 好读。

### 10.2 布局与去重

- 面板：标题 + 最多 4 键一行的按钮区（`[ up ]/[ down ]` 自动追加）+ 6 行输出（滚页）。
- 浮动入口键：`(545,900)` 设计坐标（右侧，避开光环浮层），点一下收起/展开面板。
- 宿主拥有 tag `0x4D4F44..+8`：面板 + 按钮菜单行 `+0..+7`，入口键 `+8`。**重建面板时
  只清 `+0..+7`**（否则入口键的指针被清掉，关掉面板就再也打不开），`--remove` 才全清。

### 10.3 实测（2026-11-12，客户端在宝典闪光能力页）

| 模块 | 结果 |
|---|---|
| `mail` | `<mail_unread 7B 00 05 04 00 00 00 00 [5,1024,0]>` —— 与 §9.1 记的逐字节一致 |
| `task` | `<task_info ... [0,76,0,40019,...]>` —— 76 条每日任务、任务 40019 |
| `dex` | `<pokedex_info 30B 00 02 00 00 03 e9 ... [2,0,1001,0,22,...]>` —— 箱子 1001 收 22 |
| `home`（新模块，只加 JSON） | `<home_info 19B 00×19 stage=0 id=0 level=0 exp=0 energy=0 next=0>`，服务端日志 `[cs_home_info] (no params)`（现成的零值桩） |

`--press entry,entry,info` 验证了「收起 → 展开 → 发命令」整条链路；`--remove` 报
`removed 5`，pid 不变（没重启客户端），`logcat` 里 `FATAL|signal 11` 计数为 0。

### 10.4 本轮的三个新坑

1. **`sharedDir` 必须建成 `NativeFunction`**：从 §9 抄代码时把它写成
   `base.add(0x1f35100)`（NativePointer），调用点报 `not a function`，堆栈指向
   `sharedDir().add(0xb0)` 那一行——看起来像场景树坏了，其实只是少了一层包装。
2. **入口键要在面板之后建**：`buildPanel` 会重置 `items/places` 记账，先建入口键会被抹掉，
   `--press entry` 直接报「没有这个按钮」。
3. **`--press` 的名字来自 label 而不是命令号**：`slug("[ info ]") -> info`，同一模块里
   label 重复时自动加 `_<cmd>` 后缀。
4. **`rpc.exports` 里不能碰 cocos**：`--fire` 走 frida 的 JS 线程，在那里
   `CCLabelTTF::setString` 直接 `abort was called`（就是 §9.2 第 1 条的另一个出口）。
   所以 `fire` 只把日志行记进队列（`pushDeferred`），等回包 hook（跑在客户端自己的
   线程上）一起渲染。

## 11. 模块二：家园种植（`tools/modules/farm.json`）

> 主机一行没改：`frida_module_host.py` 是数据驱动的，加模块 = 加一个 JSON。
> 规格见 `M22_HOMELAND_FARM.md`。

```bash
export PATH="$HOME/android-sdk/platform-tools:$PATH"
# 先确保 805 种植园的建筑等级 ≥ 1（新库默认 0，主城画灰；只需一次）：
~/pkq-venv/bin/python -u tools/frida_module_host.py --module home --fire 5143:5144:00000002
# 点主城的「种植园」进家园场景，再跑六条：
~/pkq-venv/bin/python -u tools/frida_module_host.py --module farm \
  --press info,seed,energy,log,harvest,uproot \
  --expect homestead_info,homestead_seeding,homestead_addenergy,homestead_log,homestead_harvest,homestead_uproot
~/pkq-venv/bin/python -u tools/frida_module_host.py --remove
grep -E "homestead" /tmp/pkq_srv.log | tail -12
```

按钮与载荷（`payload` 是裸字节的 hex）：

| 按钮 | 请求 | 载荷 | 回复 |
| --- | --- | --- | --- |
| `[ info ]` | 0x4eed | 空 | 0x4eee |
| `[ seed ]` | 0x4ef7 | `017535`（机器 1，种子 30005） | 0x4ef8 |
| `[ harvest ]` | 0x4ef5 | `01` | 0x4ef6 |
| `[ uproot ]` | 0x4ef3 | `01` | 0x4ef4 |
| `[ energy ]` | 0x4eff | `0000000101`（地主 roleID 1，机器 1） | 0x4f00 |
| `[ log ]` | 0x4f02 | 空 | 0x4f03 |

三件事和 `home` 模块不一样，下次照着抄的时候容易踩：

1. **一行机器 24 字节，不是一整个列表**：0x4ef8 / 0x4ef6 / 0x4ef4 都是单行
   （`u8 number, u16 seed, u32 end, u32 harvest, u32 addEnergy, u32 addEnergyStop,
   u8 productTimes, u32 start`），`decode` 直接写 8 个字段，不需要 `repeat`。
2. **只有 0x4eee 带数量**：它的前缀是「角色名 + 十个字段 + `u16 count` + n × 机器」，
   所以 `farm.json` 里 4eee 用 `repeat` + `count`，其它三个不用。
3. **`handler` 是运行时偏移，不是 Ghidra 地址**：宿主做的是 `base + handler`，
   所以 JSON 里要写 `Ghidra vaddr - 0x100000`。4eee 是
   `PM_HomeLandInterface::sc_homestead_get_info @0x13f02fc` → `12f02fc`；
   三个动作**不要共用** `updateMachineWithSerBuffer @0x16f7314`（那会在同一个入口
   重复 peek 同一行），分别 hook `PM_LayerHomeLandMain::sc_homestead_seeding
   @0x16f7838` / `sc_homestead_harvest @0x16f789c` / `sc_homestead_uproot_seed
   @0x16f7984` → `15f7838` / `15f789c` / `15f7984`；0x4f00 是 `12f07b4`，
   0x4f03 是 `12f0a20`。早期版本六个 handler 全写成 Ghidra 地址，偏了 1 MiB，
   `--expect` 一条都不命中。
4. **整族回包都是场景作用域的**：0x4eee 挂在
   `registerResponseObject(0x4eee, this+0x80)` 的 vtable 槽上，**只有家园场景活着时
   才会被调用**；在主城按 `[ info ]`，服务端会回 185 字节，但客户端不会进
   `sc_homestead_get_info`。**2026-11-13 已进场景**：主城入口是 **805 种植园建筑**
   （`xml/functions` 的 `type=805`，客户端 local id `0x325`，不是 401 的图标），
   灰掉是 `homeland_build` 的 server type 2 = 0；用 `cs_home_build` 0x5143 升到 1
   后建筑亮起。点进去后 `cs_homeboss_info` 0x3d55 的 stub 会让
   `PM_HomeBossImage::getCard()` 空指针崩 GLThread，服务端现在静默它（`M22` §4.2）。
   进场景后六条 `--expect` 全 PASS，不再 fire-and-forget。
5. **加能量的两个语义坑**（改 `farm.json` 时最容易被字段名骗）：
   `addEnergy` 是**收获加成百分比**（机器面板 `sprintf("%d%%")`，收获按它缩放），
   `addEnergyStop` 是**冷却结束时间**，不是「加速到什么时候」；
   0x4f00 的第一个 `u32 roleID` 必须等于**地主**的 id，否则客户端整帧丢弃。

## 12. 模块三：龙穴 / 巨龙遗迹（`tools/modules/dragon.json`）

> 规格见 `M23_DRAGON.md`。这一屏是「第三个模块不改宿主」的验证：面板是纯 JSON，
> 宿主只多了一项能力 —— `decode` 支持 `u64`（§12.2）。

```bash
export PATH="$HOME/android-sdk/platform-tools:$PATH"
for step in "info dragon_info" "war dragon_war" "sign dragon_sign" \
            "hit20 dragon_attack" "box1 dragon_box" "buy dragon_buy"; do
  set -- $step
  ~/pkq-venv/bin/python -u tools/frida_module_host.py --module dragon \
      --press $1 --expect $2
done
# 0x3a22 没有可截的解析方，fire-and-forget
~/pkq-venv/bin/python -u tools/frida_module_host.py --module dragon --press unreq
~/pkq-venv/bin/python -u tools/frida_module_host.py --remove
```

| 按钮 | 请求 | 载荷 | 回复 |
| --- | --- | --- | --- |
| `[ info ]` | 0x3a0f | 空 | 0x3a10（82B） |
| `[ war ]` | 0x3a11 | 空 | 0x3a12（639B = 1+4+2+20×29+2+2+40+4+2+2） |
| `[ sign ]` | 0x3a0d | `14`（岛号 20） | 0x3a0e（1B status） |
| `[ unreq ]` | 0x3a21 | 空 | 0x3a22（**截不到**，见 §12.4） |
| `[ hit20 ]` | 0x3a18 | `00000078`（targID 120） | 0x3a19（250B，含战斗块 + 岛屿段 + 奖励） |
| `[ box0 ]` / `[ box1 ]` | 0x3a1c | `00` / `01` | 0x3a1d（**截不到**，见 §12.4） |
| `[ buy ]` | 0x3a1f | 空 | 0x3a20（9B：status + u16 + buyLeft + buyNowGold） |

两条回复都是**全量快照**，没有状态码，`handler` 是
`sc_carlos_relic_info @0x12699d0` / `sc_carlos_relic_war_base_info @0x126c970`
（Ghidra 地址减 `0x100000`）。

### 12.1 这一屏不需要点入口

`TK_SceneLoading::initDataOnFrame` 是这两条命令的调用方之一，所以**客户端一进场景就会
自己发**；服务端日志里每次加载都有 `[world] dragon info …` 与 `[world] dragon war info …`。
面板按钮只是「再要一次」，用来让宿主 hook 到解析函数并 peek 整帧。

### 12.2 新坑：`decode` 原来不支持 `u64`

第一版 `dragon.json` 用了 `{"t":"u64"}` 读岛屿的 `maxHp`/`nowHp`，而宿主的 `take()`
对未知类型返回 0 **且不前进游标**，于是第一座岛之后整帧错位（实测 `maxHp=0`，
下一行 `targID` 变成 100000 / 0 / …）。现在 `u64` 用两个 u32 拼（JS 数字在 2^53 内精确），
同一帧一字不差。**以后哪个模块要读 `u64`，先确认宿主认识这个类型。**

### 12.3 读回管理器的字段：`tools/frida_dragon_state.py`

面板只能证明「字节没发错」，要证明「客户端真的解析进去了」得读 `PM_DragonManager`：

```bash
~/pkq-venv/bin/python -u tools/frida_dragon_state.py
# boxes=3
# rows island=20 role=1 craft=0
# canBattleTime=3 planeLevel=1 buyNeedGold=20000 buyLeft=3
# isSign=1 isInWar=1 endTime=1794585600 bigBossLong=1794585600
# attack=0 damage=0 punishState=0 punishTime=0
```

做法：在 `drawScene` 的 `onEnter` 里第 1 帧调 `cs_carlos_relic_info` /
`cs_carlos_relic_war_base_info`（`PM_DragonManager::cs_*` 是成员函数，先 `getInstance()`），
第 90 帧读字段；行数不是读 map 大小，而是**数构造函数的调用次数**
（`PM_Dragon_island::create` / `PM_Dragon_Role::create` / `PM_Carlos_Player::create`），
因为 `std::map` 的内部布局（`_M_node_count` 在树头的哪个偏移）不值得猜。

### 12.4 两条截不到的回包

| 回包 | 解析方 | 为什么截不到 |
| --- | --- | --- |
| 0x3a1d | `PM_LayerDragonReward::onServerMsgRecv @0x1590408` | 挂在**奖励面板自己**注册的 response object 上；面板没开就没人接这条推送。宝箱只能靠服务端日志 + `select box_opened from dragon` |
| 0x3a22 | `PM_DragonManager::onServerMsgRecv @0x136ce44` 内联 | 它的第二个参数不是 `SerBuffer*`（是 `*(SerBuffer**)(param_2 + 0x18)`），宿主 `peekBytes(this.context.x1)` 读到 0 字节 |

0x3a22 虽然截不到，但**客户端确实消费了它**：status 1 时主城会飘一条
`您离开了巨龙遗迹的队列！`——这也是这个玩法在客户端里的名字。

攻击帧里还有一个尺寸陷阱：战场帧的岛屿行是 `PM_Dragon_island::update` 的 29 字节
（`u32 targID` 开头），攻击帧用的是 `updatePart` 的 **25 字节（没有 targID）**，
`dragon.json` 的 `dragon_attack` decode 按 25 字节写；按 29 字节写会让后面的奖励整段错位。
