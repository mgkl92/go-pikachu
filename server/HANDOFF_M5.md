# M5 交接：让原版客户端从启动走到主城

> **已归档里程碑（M5）**：该阶段已收口，本文件不再更新。
> 入口是 `HANDOFF.md`；现状是 `HANDOFF_NEXT.md`。
> 仍然值得查的：§6「不要重复的判断」、地址表、崩溃根因。

本文件是给下一个会话的**自包含交接提示词**。读完这一份即可开工，
不需要回头读 `NEXT_STEP.md` 的 69 条续记（需要细节时再查）。

---

## 0. 2026-11-02 更正（覆盖 4.8 / 5.1，先读这一节）

前一版把 `+0x188` 当成 `initData` 写一次、此后永不变的"阶段号"，这个前提是错的。
本轮用反汇编 + 实机把整条计数链跑通了：

### 0.1 `+0x188` 是在 `onServerMsgRecv` 里逐条递增的

`initData` 里的 `str w19,[x20,#0x188]` 中 `w19 = 0`（`mov x19,#0`），只是清零。
真正的写入在 `onServerMsgRecv @0x1e4abdc`，共 5 段 `ldr/add #1/str`：

```
0x1e4aff8  ldr w0,[x22,#0x188]; add w0,w0,#1; str w0,[x22,#0x188]
0x1e4b128  同上（公共 log 块）
0x1e4b1c8  同上
0x1e4b220  同上
0x1e4b334  同上
```

每条被跟踪的应答处理完都会 `unregisterResponseObject`，所以同一条命令只计一次。
`tick` 的 `cmp w0,#0x11; b.le ret` 语义是 **"18 条数据全到才继续"**（>17）。

**会 +1 的 18 条命令**（这就是 M5 的完整等待集）：

```
0x2776 0x27AA 0x27DA 0x283F 0x28AC 0x28BB 0x28D3 0x296D 0x2984
0x298E 0x2A32 0x2A96 0x2AFA 0x2D52 0x3B62 0x3B67 0x3C9F 0x4012
```

另有 7 条虽被 `initData` 注册、但 `onServerMsgRecv` 的分发里没有分支，
**不会 +1**：`0x28DC 0x28E6 0x2917 0x296A 0x2B5E 0x2F46 0x2F47`。

### 0.2 真正缺的只有 3 个协议点（不是 9 个 handler）

| 命令 | 实际情况 | 服务端原来的问题 |
|---|---|---|
| `0x28BB` | 是 `cs_ger_info 0x28A1` 的应答；客户端请求对象的 `+0x20` 就是 `0x28BB` | `ResponseCommandFor` 一律 `+1`，回成了 `0x28A2` |
| `0x2984` | `ItemManager::sc_item_bag`，是全量背包快照，客户端不发对应的 `cs_*` | 从不发送；`cs_item_bag 0x2969` 的 `+1` 应答 `0x296A` 是 `sc_item_new` |
| `0x3B67` | 团队战力广播，`TK_TeamData` / 加载场景都等它，没有发送方 | 从不发送 |

`0x3B62` **不是**缺失：它就是 `cs_trSpecial_info 0x3B61` 的 `+1` 应答，handler 早就存在。
`0x28BB` 的 handler（`Handle_TK_GerManager__cs_ger_info`）也存在，只是应答号错。

### 0.3 已改（`pkq/server`）

- `include/pkq/frame.hpp`：`ResponseCommandFor(0x28A1) -> 0x28BB`，并加自检。
- `src/world.cpp`：`OnItemBag` 追加 `0x2984` push；`OnGerPosList` 追加 `0x3B67` push；
  新增 `TakePushes()`，`src/main.cpp` 在正常应答后按序写出。
- `src/world.cpp` / `src/repository.cpp`：新增 `EnsureRoleBound()` + `LoadFirstRole()`。
  强制加载走的是新 socket、不发 `cs_account_login`，没有角色时所有 role 应答都是
  1 字节错误包；现在自动绑定 DB 里第一条角色。
- `tools/vertical_slice.py`：跳过 `0x2984/0x3B67` 这两条 push；`cs_ger_info` 允许 `0x28BB`。
- M6 起客户端用 `fix26`（fix20 + `showHarm2` 空实现）；`m5_launch.sh` 默认生成 fix26。

### 0.4 实测结果与新的卡点

修完后单会话实测：`+0x188` 从 0 涨到 **12**（修前只有 1~2），
`0x28BB / 0x2984 / 0x3B67` 三条都在 `onServerMsgRecv` 里被观察到并 +1。

**真正的根因（客户端侧）**：`SocketClient::lazyInitThreadSemphore @0x1129cbc`
是 check-then-set 竞态。20 个模块同时 `Send`，每个都看到"已初始化"字节为 0，
于是各自创建 connect/recv 线程；所有 recv 线程都从 `[SocketClient+0x20]`
读同一个 fd，互相抢字节，日志里成片 `error get <巨大数字>`
（把 kind/cmd/payload 当成了长度）。这是"应答发了但场景收不到"的唯一原因。

### 0.5 M5 达成（2026-11-03）

客户端补丁（`tools/patch_client_loading.py`，从 `libgame_fix12.so` 生成
`libgame_fix20.so`）：

1. `PM_AbsolvedInterface::allowShow @0x118762c` 返回 false：
   跳过会加载空 Spine 路径的"解封入口"，否则 `spSkeleton_create(NULL)` 崩。
2. `NSGameHelper::setRoleHeadFrame @0x11421e8` 直接 ret：
   头像框查动态表 82，该表未由加载应答填充；保留图层，只跳过头像框。
3. `lazyInitThreadSemphore` 的检查改成 `ldaxrb/stxrb` CAS：
   只有第一个调用者创建连接，其余等待并复用。

复现（已验证）：

```bash
python3 tools/patch_client_loading.py --in build/libgame_fix12.so \
    --out build/libgame_fix20.so
LOCAL_SO=build/libgame_fix20.so bash tools/restart_env.sh
./build/pkq-server --port 12381 --http-ports 80,11010,12380 \
    --advertise-ip 127.0.0.1 --db data/pkq.db      # 正常模式，不要加 PKQ_LOADING_SILENT
CREATE_ARG=1 ~/pkq-venv/bin/python -u tools/frida_loading_trace2.py
```

实测（**正常服务端、`CREATE_ARG=1`、无注入**）：

```
error get = 0
recv #1..#20 全部按序到达（0x296A/0x28DC 不计数，其余 18 条 +1）
idx = 18
TK_SceneMain::init loading time 0.556256
主城画面：货币栏、功能入口、扭蛋/商店、角色、剧情提示
```

现在只剩一个"去 frida"的问题：`TK_LayerFirstLogin::sc_account_login @0x1d07cdc`
调用的是 `create(false)`，而 tick 的 `+0x18d==0` 分支只建 `TK_LoginNotice`；
主城必须 `create(true)`。自然流程的服务器列表行点击是空函数，所以加载场景仍需
frida 安装（或把 0x1d07cdc 的 `mov w0,#0` 改成 `#1`，并让 server list 自动进入）。

---

## 1. 目标与当前状态

**总目标**：`pkq/server`（自建 C++ 服务端）+ 原版真客户端 `net.crimoon.pm.quickgame`
联调，让游戏能正常运行、不依赖 frida。

**里程碑**：M1✓ M2✓ M3✓ M4✓ **M5（进主城）← 当前** M6 战斗/挂机 M7 持久化

**M5 当前卡点（一句话）**：
`TK_SceneLoading` 每帧在跑、已发出 204+ 条 `cs_*` 且服务端零 unhandled，
但它内部的阶段字段 `[TK_SceneLoading+0x188]` 恒为 1，`tick` 因此每帧提前 return，
永远走不到建主城的那一步。

**已验证的关键实验**：把 `+0x188` 硬写成 18 → 客户端立刻多发了 6 条 `cs_*`
（说明大门判断正确），随后崩溃（说明后续阶段依赖的数据还不完整）。

---

## 2. 环境（每次开工必须先跑）

```bash
cd ~/pi-cwd/20261023/pkq/server
export PATH="$HOME/android-sdk/platform-tools:$PATH"
```

### 2.1 模拟器（唯一支持的方式，GPU 后端必须是 swiftshader）

```bash
$HOME/android-sdk/emulator/emulator -avd pkq -gpu swiftshader_indirect \
    -no-snapshot-save -no-audio &
```

> **不要用 Metal/宿主 GPU**：会导致 cocos `Failed to link program: 61`，画面全黑。
> 这是历史黑屏问题的根因，已确认。判据：非黑像素从 13.72% 升到 88.33%。

### 2.2 服务端（必须先起，且启动后不要重启）

```bash
./build/pkq-server --port 12381 --http-ports 80,11010,12380 \
    --advertise-ip 127.0.0.1 --db data/pkq.db > /tmp/pkq_srv.log 2>&1 &
```

> `--http-ports` 必须含 **12380**。
> 客户端会缓存 server_list，**启动客户端后中途重启服务端不会重连**。

### 2.3 设备侧环境（一键）

```bash
adb root && sleep 3
bash tools/restart_env.sh          # 修 DNS、校验并重推 so、重启 frida-server、
                                   # 装 reverse 规则与 DNAT
adb shell "nohup /data/local/tmp/frida-server >/dev/null 2>&1 &"
```

`restart_env.sh` 默认推 `build/libgame_fix12.so`
（md5 `2b7a1694b632ad42729773a8d522051a`，**3/3 稳定的基线，不要换成 fix14**）。

### 2.4 启客户端并等待

```bash
adb logcat -c
adb shell am force-stop net.crimoon.pm.quickgame; sleep 2
adb shell am start -n net.crimoon.pm.quickgame/com.crimoon.common.SplashActivity
sleep 95

# 判据（必须先 logcat -c，否则读到上一轮残留）
adb logcat -d | grep -oE "init (successed|failed)|go to : [A-Za-z_]+" | tail -3
```

正常应看到 `init successed` + `go to : TK_SceneServerList`。

### 2.5 frida 环境

- 解释器：`~/pkq-venv/bin/python`（frida 16.7.19）
- **必须 `adb shell pidof net.crimoon.pm.quickgame` → `dev.attach(pid)`**
  （`enumerate_processes()` 看不到本包，`attach('<pkg>')` 会抛 `ProcessNotFoundError`）
- 探针一律放 `server/tools/`，脚本内加硬超时：

```python
signal.signal(signal.SIGALRM, lambda *_: (print('HARD-TIMEOUT'),
                                          sys.stdout.flush(), os._exit(0)))
signal.alarm(45)
```

- 跑长任务用 `nohup ~/pkq-venv/bin/python -u tools/x.py > /tmp/x.log 2>&1 &`
  另起命令 `sleep N; cat /tmp/x.log`，绕开工具 400s 超时
- **必须 `python -u`**，否则 stdout 缓冲导致日志 0 字节

---

## 3. 硬约束（违反会浪费整轮）

1. **只能改 `libgame.so` 并 adb push**。改 APK 重签 → 进程静默退出（有签名校验）。
2. **frida 的 Java 桥在本 app 上完全不可用**。三种写法全部失败：
   `Java.perform` 静默挂起、`Java.performNow` 杀死进程、`setImmediate` 延迟版同样。
   **不要再试**。
3. **cocos 的 UI/场景调用必须在渲染线程**：`create` / `activate` / `replaceScene`
   直接在 JS 线程调用会 hang 到 `frida.TransportError: timeout`。
   做法：hook `CCDirector::drawScene @0x1f36748` 的 `onEnter`，跳 N 帧后执行。
   （已在 `create()` 和 `activate()` 上各验证一次）
4. **不要在高频函数里调 `Thread.backtrace()`** —— 会改变启动时序，造成假阴性。
5. **判定流程是否推进只看 logcat 判据**，并且**必须先 `adb logcat -c`**。
   hook 零命中在流程未到达时无意义。
6. **做对照实验再下结论**：
   - 判断"点击是否生效"要用同类目标对照（Android 原生 view 点得动 vs cocos 点不动）
   - 判断"重复日志是否异常"要先确认频率是否符合正常协议行为
   - 判断"分支是否跳过某段"要先确认跳转目标是否仍在同一函数内
   （这三条都是本会话踩过的坑，各浪费过一整轮）
7. **到新场景后 UI 要约 60 帧才建好**，早于 60 帧枚举会得到空结果。

---

## 4. 已确证的事实（可直接依赖）

### 4.1 帧格式（双向不同）

```
C->S: [u16 BE len][u8 flag][u16 BE cmd][payload]
S->C: [u32 BE len][u8 kind][u16 BE cmd][payload]
应答 cmd = 请求 cmd + 1
```

### 4.2 渲染

- 黑屏根因 = GPU 后端，用 `swiftshader_indirect` 解决，与协议/资源无关。

### 4.3 客户端 UI 结构（决定性发现）

**`TK_SceneServerList::tableCellTouched @0x1e57c78` 是 4 字节空函数（只有 `ret`）**。
即服务器列表那一行**没有绑定任何点击处理逻辑**。
该场景唯一注册的 CCB 菜单选择器是 `onCloseClick` → `onBackClicked`（关闭面板）。

**推论**：客户端没有"点服务器 → 登录"这条正常路径。之前多轮围绕
"浮层吃掉触摸 / D-pad / 触摸注入 / CCMenuItem::activate" 的排查**方向全错**。

### 4.4 自然流程：零协议请求

不挂 frida 冷启动 110 秒：`cs_` 协议请求数 = **0**，服务端只收到 HTTP：

```
GET  /<productCode>-<channel>.html -> 200
POST /v1/api/init                  -> 200
POST /v1/system/init               -> 200
POST /v2/users/checkVersion
```

即客户端走完 SDK 初始化就停住，**从不打开游戏 TCP 协议连接**。

### 4.5 加载链路（实测）

在渲染线程执行 `TK_SceneLoading::create(false)` + `replaceScene` 后：

- 客户端自己发 `cs_account_login`（`TK_SceneLoading::cs_account_login @0x1e49d98`）
- 随后爆发式拉数据：**204+ 条 `cs_*`，117 类命令，服务端零 unhandled**
- `create(true)` 会**直接崩溃**，只能传 `false`
- 场景节点：`15TK_SceneLoading`（`TK_MessageBox3` 子节点是"加载中"提示，
  会自己消失，**不是错误框**，别追它）

### 4.6 转场发生地

`TK_SceneMain::scene` 全文只有 2 个调用点：

```
0x1e49c90  ← 在 TK_SceneLoading::tick(float) @0x1e49a60 里   ★ 真正的转场
0x1e49d6c  ← 在 toEngerGame @0x1e49d58 里
```

**`toEngerGame` 全文无调用者 = 死代码**。强制调用它会崩在
`PM_LayerCommand` 构造后的 `0x38`（因为跳过了正常初始化）。**不要走这条路。**

### 4.7 tick 的完整门槛逻辑

```
0x1e49af8: ldr   w0, [x20, #0x188]      ; seq（实测恒为 1）
0x1e49afc: cmp   w0, #0x11              ; 与 17 比
0x1e49b00: b.le  0x1e49c50              ; seq <= 17 → 跳到收尾块 → ret  ★ 当前走这里
0x1e49b04: ldrb  w0, [x20, #0x18e]
0x1e49b08: cbz   w0, 0x1e49c50
0x1e49b0c: ldrb  w0, [x20, #0x18c]
0x1e49b10: cbnz  w0, 0x1e49cb4
0x1e49b28: bl    SocketClient::getInstance()
0x1e49b30: bl    SocketClient::canAutoConnect(2)
0x1e49b38: bl    CCNode::unscheduleAllSelectors()
0x1e49b3c: ldrb  w0, [x20, #0x18d]
0x1e49b40: cbnz  w0, 0x1e49c7c          ; ← 进入主城的块
...
0x1e49c7c: bl    PM_LoadingManager::getInstance()
0x1e49c80: bl    PM_LoadingManager::onEnterGame()      ★ 进入游戏
0x1e49c90: bl    TK_SceneMain::scene(true)             ★ 建主城
```

**注意 `0x1e49c50` 是函数收尾块（恢复寄存器 + ret），不是转场块。**
`seq <= 17` 的语义是"本帧不推进，直接返回"。

### 4.8 `+0x188` 只在初始化时写一次

在 `TK_SceneLoading` 代码范围（0x1e48000–0x1e4c000）内，`+0x188` 只有**一个**写入点：

```
0x1e48fc0: str w19, [x20, #0x188]      ; 在 TK_SceneLoading::initData @0x1e48d28 里
```

同一函数还写 `+0x18e`（byte）与 `+0x190`（word），并调用
`SocketClient::registerResponseObject` 注册 24 个应答回调。

**所以 `seq` 不是会自增的进度计数**，而是 `initData` 设定的一次性初始值
（实测 = 1）。要让它 > 17，只能是某个**应答回调**改它。

### 4.9 `initDataOnFrame` 每帧在跑但不推进

hook `initDataOnFrame @0x1e4914c` 6 秒 → **calls=106**（约每帧一次），
但 `+0x188` 仍是 1。它每帧发一批 `cs_*`：

```
cs_item_bag / cs_item_equip / cs_item_use_info / cs_daily_get_list /
cs_plane_item_equip / cs_largefight_item_equip / cs_item_decompose_again_cost /
cs_item_decompose_by_money_cost / cs_hist_get_list / cs_mail_unread_num / cs_role_info
```

---

## 5. 下一步（下轮直接做这个）

### 5.1 首要任务：找到哪个应答把 `+0x188` 改成 > 17

`initData` 注册了 **24 个 `sc_*` 应答回调**（`registerResponseObject` 的 `mov w1, #imm`），
命令号如下。按 `sc = cs + 1` 反推出对应的 `cs_*`：

| 注册的 sc cmd | 对应 cs cmd | cs 名字 | 服务端是否有 handler |
|---|---|---|---|
| 0x2776 | 0x2775 | cs_role_info | 有 |
| 0x27AA | 0x27A9 | cs_role_get_guide_state | 有 |
| 0x27DA | 0x27D9 | cs_battle_progress | 有 |
| 0x283F | 0x283E | cs_message_notice | 有 |
| 0x28AC | 0x28AB | cs_ger_pos_list | 有 |
| 0x28BB | 0x28BA | **表里没有** | **缺** |
| 0x28D3 | 0x28D2 | cs_ger_lieu_pos_list | 有 |
| 0x28DC | 0x28DB | cs_ger_lieu_info_list | 有 |
| 0x28E6 | 0x28E5 | **表里没有** | **缺** |
| 0x2917 | 0x2916 | **表里没有** | **缺** |
| 0x296A | 0x2969 | cs_item_bag | 有 |
| 0x296D | 0x296C | cs_item_equip | 有 |
| 0x2984 | 0x2983 | **表里没有** | **缺** |
| 0x298E | 0x298D | cs_item_use_info | 有 |
| 0x2A32 | 0x2A31 | cs_pvp_get_list | 有 |
| 0x2A96 | 0x2A95 | cs_stone_info | 有 |
| 0x2B5E | 0x2B5D | **表里没有** | **缺** |
| 0x2D52 | 0x2D51 | cs_gather_get_list | 有 |
| 0x2F46 | 0x2F45 | **表里没有** | **缺** |
| 0x2F47 | 0x2F46 | **表里没有** | **缺** |
| 0x3B62 | 0x3B61 | **表里没有** | **缺** |
| 0x3B67 | 0x3B66 | **表里没有** | **缺** |
| 0x3C9F | 0x3C9E | cs_galatica_war_base_info | 有 |
| 0x4012 | 0x4011 | cs_maintask_info | 有 |

**这 9 个"表里没有"的命令是首要嫌疑** —— 客户端注册了应答回调，但服务端
根本不会发对应的 `sc_*`（因为连 `cs_*` 请求都不存在），于是加载永远等不到。

### 5.2 具体步骤

1. **确认哪个应答会改 `+0x188`** —— 直接用现成工具：

   ```bash
   ~/pkq-venv/bin/python -u tools/frida_goto_loading.py    # 装 loading 场景
   ~/pkq-venv/bin/python -u tools/frida_watch_stage.py     # 监视变化 + 应答
   ```

   `frida_watch_stage.py` 每帧读 `+0x188`，一变就打印新旧值；同时打印每个
   `onServerMsgRecv`。把变化时刻与服务端 `/tmp/pkq_srv.log` 的最后几条对齐，
   就能指出是哪个 `sc_*`。

   若始终不变：用 `MemoryAccessMonitor` 监视该地址，或反汇编
   `TK_SceneLoading::onServerMsgRecv @0x1e4abdc`（0x990 字节）找
   `add x?, x?, #0x188` + `str` 的间接写入。

   > 注意：全库有 851 处 `str ..., #0x188`（这个偏移在很多类里都用），
   > 静态搜索没用，必须靠运行时观察。

2. **补服务端 handler**：对确认缺失的 cmd，在 `src/generated_handlers.cpp`
   加 `dispatcher->Register(0xXXXX, "cs_...", Handle_...)`，字段结构从客户端
   解析函数反汇编得出（套路见 5.3）。

3. **验证**：重启客户端 → frida 装 `TK_SceneLoading::create(0)` →
   观察 `+0x188` 是否增长过 17 → 场景是否变成主城。

### 5.3 通用逆向套路（已验证有效）

**从服务端 handler 名反推客户端类名**（本会话最有用的一招）：

```
server: Handle_PM_PlaneEquipManager__cs_plane_equip_info
        ↓ 类名直接来自 handler 名
client: objdump -T build/libgame_fix12.so | grep PM_PlaneEquipManager
        → PM_PlaneEquipManager::getInstance @0x...
        → PM_PlaneEquipManager::cs_plane_equip_info @0x...   (发送函数)
        → PM_PlaneEquipManager::sc_plane_equip_info @0x...   (解析函数)
```

- **发送函数不碰 cocos，可以直接在 JS 线程调用**（与 `create`/`activate` 不同）
- 解析函数的字段顺序：反汇编后看 `bl SerBuffer::ReadUINT8/16/32/64` 的调用序列，
  照抄到服务端 `WriteU8/16/32/64`
- 示例（已验证吻合）：`sc_plane_equip_info` 读 3×U16 + 2×U8 + 1×U64 = 16 字节

### 5.4 其它有用的观察手段

- **读场景里所有 label 文本**：`tools/frida_dump_labels.py`
  （用已导出的 `CCLabelTTF::getString @0x1f48c34`，无需 hook `setString`）
- **dump 场景树**：`tools/frida_dump_scene.py`（打印 tag / 位置 / 尺寸 / RTTI 类名）
- **RTTI 取类名要二次解引用**：

```js
var vt = obj.readPointer();               // vtable
var ti = vt.sub(8).readPointer();         // type_info
var np = ti.add(8).readPointer();         // ← 必须这一步
return np.readUtf8String();               // 'N7cocos2d7CCSceneE'
```

- **扫描对象成员指针时判 vtable 而不是判地址**（对象在堆上，只有 vtable 在模块内）：

```js
if (!inModule(v.readPointer())) continue;   // 正确
// if (!inModule(v)) continue;              // 错误，会得到 0 结果
```

- 类名带长度前缀：`18TK_SceneServerList`、`15TK_SceneLoading`，匹配用子串

---

## 6. 关键地址表（`libgame_fix12.so`，md5 `2b7a1694...`）

```
# TK_SceneLoading
create(bool)              0x1e48ff8   init(bool)          0x1e4a2ac
initData()                0x1e48d28   ← 写 +0x188/+0x18e/+0x190，注册 24 个回调
initDataOnFrame()         0x1e4914c   tick(float)         0x1e49a60
cs_account_login()        0x1e49d98   onServerMsgRecv()   0x1e4abdc
toEngerGame()             0x1e49d58   ← 死代码，无调用者，别用
clearData()               0x1e489f0   initConnect()       0x1e4a2a8 (空 ret)
门槛 ldrb [x20,#0x18d]    0x1e49b3c
进入块                    0x1e49c7c   ← onEnterGame + TK_SceneMain::scene

# 主城
PM_LoadingManager::getInstance  0x18d9680
PM_LoadingManager::onEnterGame  0x18d9774
TK_SceneMain::scene(bool)       0x1e5039c
PM_LayerCommand::PM_LayerCommand() 0x13fec70

# 服务器列表
TK_SceneServerList::create      0x1e58290
TK_SceneServerList::tableCellTouched 0x1e57c78  ← 空 ret
TK_SceneServerList::initData    0x1e59350 (init)
TK_ServerList::getInstance      0x1e5de88

# 启动/登录
PM_LayerGameStartCheck::CheckOver  0x1576c54
PM_LayerGameStartCheck::init       0x1576e74
PM_LayerStart::scene               0x17fdb94
TK_SDKManager::getInstance         0x1165820
TK_LayerFirstLogin::sc_account_login 0x1d07170  (flag2==1 分支 0x1d07cdc)

# cocos
CCDirector::sharedDirector  0x1f35100   (+0xb0 = running scene)
CCDirector::drawScene       0x1f36748   ← 渲染线程 hook 点
CCDirector::replaceScene    0x1f35c9c
CCScene::create             0x1f4dc08
CCNode::getChildren         0x1f29940   getTag 0x1f29a0c
CCNode::getPosition         0x1f29938   getContentSize 0x1f299c0
CCArray::count              0x1f3311c   objectAtIndex 0x1f3313c
CCMenuItem::activate        0x1f560cc
CCLabelTTF::getString       0x1f48c34

# 网络
SocketClient::getInstance        0x112a268
SocketClient::canAutoConnect(int) 0x1129f1c
SocketClient::registerResponseObject 0x112bcec   (第 2 参数 w1 = sc cmd id)
```

---

## 7. 工具清单（`server/tools/`）

| 脚本 | 用途 |
|---|---|
| `restart_env.sh` | 一键修 DNS / 重推 so / 重启 frida-server / 装 reverse+DNAT |
| `frida_dump_scene.py` | dump 场景树（tag/位置/尺寸/RTTI） |
| `frida_dump_labels.py` | 读场景里所有 `CCLabelTTF` 文本 |
| `frida_goto_serverlist.py` | 渲染线程装 `TK_SceneServerList` |
| `frida_goto_loading.py` | 渲染线程装 `TK_SceneLoading::create(0)`（**本轮起点**） |
| `frida_watch_stage.py` | 监视 `TK_SceneLoading+0x188` 变化 + 每个 `onServerMsgRecv`，用来定位哪个应答推进阶段 |
| `frida_probe_loading_stage.py` | 附着到已存在的加载场景，打印 `+0x188/+0x190` 与每个应答的 cmd（注意 cmd 要按大端读 wire 字节） |
| `frida_loading_trace.py` | 单会话内安装场景 + trace；**不要**和 `frida_goto_loading.py` 分两个会话跑，Interceptor 会互相覆盖 |
| `frida_loading_trace2.py` | 纯安装 + trace（不发登录/握手），`CREATE_ARG=0/1` 控制 `create(bool)` |
| `frida_loading_trace3.py` | 安装 + 检查 `+0x188`、recv fd；带 `lazyInitThreadSemphore` 互斥实验 |
| `frida_recv_trace.py` | 只记录每个 recv 线程读到的 4 字节长度，用来抓流错位 |
| `frida_force_maincity.py` | 等 idx 稳定后强写 `+0x18d/+0x18e/+0x188`，看 `onEnterGame`/`TK_SceneMain` |
| `capture_loading_replies.py` | 用 Python 客户端抓 18 条加载应答的真实 payload（含两条 push） |
| `capture_all_replies.py` | 回放 217 条录制的请求，抓完整 218 条应答 |
| `frida_record_requests.py` | 在 `SocketClient::Send` 上录制客户端真实请求（cmd + payload） |
| `frida_offline_loading.py` | 吞 send + 注入 18 条，最小离线验证（18 条版本） |
| `frida_offline_silent.py` | 服务端 `PKQ_LOADING_SILENT=1` 时注入 18 条（不替换 libc send） |
| `frida_offline_full.py` | 注入完整 218 条（会触发内存压力，4GB AVD 仍可能被 LMK 杀） |
| `frida_inject_loading.py` | 直接 `testResponse` 注入 19 条；`testResponse` 会自己加 u16 len |
| `patch_client_loading.py` | 从 fix12 生成 fix20（allowShow=0、headFrame=ret、CAS 竞态修复） |
| `frida_goto_maincity.py` | 渲染线程调 `TK_SceneMain::scene(1)`（**会崩，见 4.6**） |
| `frida_find_table_delegate.py` | 找 `CCTableView` 的 delegate/dataSource |
| `frida_list_menu_items.py` | 枚举 `CCMenuItem` 及位置 |
| `frida_activate_server.py` | 渲染线程激活菜单项 |
| `fake_dns.py` | 按域名分流的 DNS（上游 223.5.5.5，超时 0.8s 回落 127.0.0.1） |

`frida_goto_loading.py` 的核心逻辑（已入仓，无需重写）：

```js
var sd=new NativeFunction(base.add(0x1f35100),'pointer',[]);
var rs=new NativeFunction(base.add(0x1f35c9c),'void',['pointer','pointer']);
var mk=new NativeFunction(base.add(0x1e48ff8),'pointer',['char']);
var f=0;
Interceptor.attach(base.add(0x1f36748),{onEnter:function(){
  if(f++!==3) return;
  var sc=mk(0);                 // 只能传 0，传 1 会崩
  if(!sc.isNull()) rs(sd(), sc);
}});
```

---

## 8. 已撤回的判断（不要重复走）

| 曾经的判断 | 实际情况 |
|---|---|
| cocos 黑屏是 Metal 环境限制、link 错误良性 | **错**。是 GPU 后端，必须 swiftshader |
| 登录面板在屏幕外 | **错**。`TK_LayerFirstLogin` 根本不在场景树里 |
| 红包浮层吃掉所有触摸 | **部分错**。真正原因是行点击回调是空函数 |
| `PM_LayerStart::scene()` 返回空场景 | **错**。裸 `CCScene` 是正常容器结构 |
| `CCMenuItem::activate` 能点进服务器 | **错**。该行不是 CCMenuItem |
| D-pad / HOME 循环能绕开浮层 | **错**。cocos 未实现焦点导航，PopupWindow 也不随 HOME 销毁 |
| `+0x928` 是转场门槛 | **错**。`b.ne` 的目标仍在 `tick` 内，是普通查找 |
| `cmd=0x271D` 是死循环 | **错**。它是 `cs_account_heart`，每秒一次是正常心跳 |
| session 反复新建是重连循环 | **错**。是客户端按模块并行加载的正常行为 |
| M3/M4 客户端自主发 `cs_version`/`cs_account_login` | **在 fix12 上不成立**。自然流程零协议请求，需重新核实 |
| 服务端 `sc_account_login` flag2=1 可直接进主城 | **错**。会进 `TK_SceneLoading` 但全黑且零请求 |

---

## 9. 基线自检（每轮结束前跑）

```bash
./build/pkq-server --self-test
ctest --test-dir build
python3 tools/vertical_slice.py 12380 vsi$RANDOM
```

服务端当前配置要点：`src/world.cpp` 里 `sc_account_login` 的 **flag2 = 0**
（flag2=1 会进全黑的 `TK_SceneLoading`，已实测，勿改）。

---

## 10. 一句话开工指令

> 冷启动环境（2.1–2.4）→ 用 frida 在渲染线程装 `TK_SceneLoading::create(0)` →
> 用 `MemoryAccessMonitor` 监视 `TK_SceneLoading+0x188` 的写入 →
> 找出哪个 `sc_*` 应答会把它改成 > 17（重点怀疑 5.1 表里 9 个"服务端缺失"的命令）→
> 在 `src/generated_handlers.cpp` 补 handler 与字段 → 重跑观察是否进主城。
