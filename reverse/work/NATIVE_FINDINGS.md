# libgame.so（arm64）静态侦察报告

样本：`work/libgame_arm64.so`（从 `rxjlw_971_quickgame.apk` 的 `lib/arm64-v8a/libgame.so` 抽出）
大小 46,355,232 B · **ELF64 aarch64 可执行共享库** · stripped（`.dynsym` 保留）· 构建时间戳 2022-12-30

## 1. 符号面（意外之喜）

| 项 | 值 |
|---|---|
| `.dynsym` 已定义符号 | **99,344** |
| C++ 修饰名（`_Z…`） | 91,993（可全部 demangle） |
| JNI 导出 | 45 |
| 是否 stripped | 是（但动态符号表完整保留，等于半成品符号文件） |

导出符号就是 API 清单，`llvm-nm -D` + `llvm-cxxfilt -n` 即可全量还原（见 `symbols_demangled.txt`）。

## 2. 代码组织（按 demangled 符号计数）

| 计数 | 命名空间 | 说明 |
|---|---|---|
| 1054 | `std` | 标准库 |
| 384 | `TK_RoleData` | 角色数据 |
| 269 | `ItemManager` | 道具 |
| 236 | `cocos2d` | 引擎 |
| 166 | `PM_AlubsManager` | 玩法系统 |
| 159/150 | `cocos2d::CCParticleSystem` / `CCNode` | 引擎 |
| 145 | `TK_UnionManager` | 公会 |
| 137 | `NSGameHelper` | 通用工具 |
| 130/121 | `PM_KarosManager` / `TK_SceneGame` | 系统 / 场景 |
| 123/121/120 | `TK_GerManager` / `PM_TwinsManager` / `GerTemplete` | 精灵养成 |
| 116/116/115 | `TK_ShopManager` / `PM_GalacticaManager` / `PM_ConquestManager` | 商店 / 玩法 |
| 115 | `PM_WorldRankMatchManager` | 排行 |

前缀规律：`TK_*` = 基础框架（数据/场景/管理器基类），`PM_*` = 具体玩法模块，`Proto_*` = 协议消息体。

## 3. 网络与序列化

- 网络栈：`cocos2d::extension::SocketClient`（28 个符号）+ `CCHttpClient`（10 个）
- 序列化：`Json::Value` / `Json::Reader`（jsoncpp，85 / 37 个符号）+ 自定义二进制流 `SerBuffer`
- `SerBuffer` API：
  ```
  WriteBegin()  WriteUINT8/16/32/64()
  ReadUINT16/32/64/128(void*)  ReadString()  SkipUINT16/32/64()  PreReadUINT8(void*)
  ```
  → 协议是 **长度前缀 + UINT 定长字段 + 字符串** 的自定义二进制格式，不是 protobuf（0 个 protobuf 符号）。
- 协议类仅 7 个（`Proto_maze`、`Proto_campDefense`、`Proto_pkqBook`、`Proto_soulEquip`、`Proto_ancientMyth`、`Proto_mysteryReward`、`Proto_vipCustom`），说明**通用消息走通用通道**（命令号 + Json/SerBuffer），只有少数玩法单独建类。

## 4. 服务器配置表（`strings` 直接命中，含研发遗留）

```
正式/渠道：
  http://pm101.crimoon.net:12380/                      主服网关
  http://pmzf.crimoon.net:12380/     http://pmzfpay.crimoon.net
  http://pmhllogin.crimoon.net:12380/
  http://pmapp140.crimoon.net:12380/
  http://pmcheck.crimoon.net:11010/notice?type=1|2|4   公告/检查
  http://pmhlcheck.crimoon.net:11010/
  http://pmpay.crimoon.net
  http://pmdownload.crimoon.net/pm/chn|chnzf|chnhl|chnapp/   资源包
研发遗留（不应对外）：
  http://10.0.17.178:12380/
  http://10.0.12.94:8000/update/
  http://10.10.11.13:11010/notice?type=1
  http://120.132.60.123
```
`chn/chnzf/chnhl/chnapp` 四套资源路径对应四个渠道包（正式/政府?/互联?/APP），说明同一份 `libgame.so` 通过开关切换渠道。

## 5. JNI 边界（45 个导出）

游戏侧（`com.crimoon.common.*`）：
```
CommonSdkManager:  login  payFail  payCancel  downFiles  toGameStartNative
                   toGameLogout  toSendGift  rescheckovergoLogin
CommonSDKManager:  onGuestToNormal        （注意大小写不同的两个类！）
WeiboManager:      loginSucess loginFail onLogOutSuccess shareSucess shareFail
                   shareFailRepeate enterFront enterBackGround
                   sinaAppKey sinaAppSeceret sinaName sinaURL
                   tcAppKey tcAppSeceret tcName tcURL
ProjectTK:         palyover（拼写错误保留）
LocationHelper:    SetCityName
PM_LiveManager:    toClose
```
引擎侧（`org.cocos2dx.lib.*`）：`Cocos2dxRenderer` 的触摸/渲染/按键、`Cocos2dxBitmap`、`Cocos2dxHelper`、`Cocos2dxAccelerometer`，以及 `com.chukong.cocosplay_client.CocosPlayClient_getSearchPaths`（触控科技 CocosPlay 渠道壳残留）。

## 6. 关键业务类（RE 起点建议）

| 关注点 | 类 |
|---|---|
| 登录/渠道/支付 | `TK_SDKManager`（69）、`TK_LayerFirstLogin`（78）、`PM_ShopPay`（22）、`PM_ShopSpPay`（16） |
| 角色/精灵数据 | `TK_RoleData`、`TK_GerManager`、`GerTemplete` |
| 协议编解码 | `SerBuffer`、`Json::Value`、`CCHttpClient`、`SocketClient` |
| 反调试/校验 | 符号中 `crypt` 7 处、`AES` 178 处（多为 UI 的 "Sign" 层名，如 `PM_LayerUnionPlaneSign`，需结合交叉引用甄别） |

## 7. Ghidra 一侧的状态

首次 `rea analyze --provider ghidra` 在默认启动期限（约 10 分钟）内超时，**44MB、近 10 万符号的 ELF 自动分析超出默认预算**。
已用 `REA_GHIDRA_STARTUP_TIMEOUT_MS=3600000`（60 分钟）重启分析并写 `--snapshot libgame.snapshot`，结果待回填。

> 结论先行：**纯静态符号层面已经足够开工**——协议栈、渠道开关、服务器拓扑、JNI 边界都拿到了；Ghidra 只在需要反编译具体函数体（如 `SerBuffer` 封包细节、签名算法）时才必须。

---

## 8. 协议命令与配置（追加）

### 8.1 协议命令字符串（`strings` 命中，共 40 条）

客户端→服务端（`cs_`，8 条）：
```
cs_accout_login %s     cs_version            cs_hist_more        cs_mail_more
cs_cs_ger2_unlimitlevel_up   cs_dSign_laohuji   cs_evilIrrupt_boss_info   cs__%s:%d
```
服务端→客户端（`sc_`，32 条，多为错误/调试日志）：
```
sc_accout_login      sc_ger_info %d        sc_ger_update error.    sc_mail_info / sc_mail_more
sc_hist_get_list     sc_hist_more          sc_hist_unreadNum       sc_box_item_multi
sc_item_up_equip / up_rank / pft_uprank     sc_pvp_fight / pvp_get_list
sc_trainerRear_{info,insert,mature,accelerate}    sc_maze_activate      sc_mirage_* / sc_miriage_gerlist
sc_hula_reborn %d    sc_nanm_reborn %d     sc_gather_get_list      sc_invaite_bind_weibo
sc_largefight_ger_move_pos    sc_rolebuy_energy     SC_GER_MOVE_POS / SC_GER_SELL / SC_GER_STANDUP
```
> 命令名只在日志字符串里成对出现，说明真实的命令号→处理器映射在**数据表**里而不是硬编码字符串；`cs__%s:%d` 是"命令名 + id"的日志格式，可作为定位分发函数的锚点。

### 8.2 配置资产全部加密（新问题）

`assets/xml/**` 共 1,142 个配置（514 个 `chapter/`、176 个顶层、85 个 `item/`…），扩展名统一为 `.xb`，例如：
```
assets/xml/commonconfig.xb (10,633B)   assets/xml/platform_config.xb (4,298B)
assets/xml/weiboconfig.xb  (3,231B)    assets/xml/role_vip_config.xb (4,645B)
```
已排除的变换：gzip / zlib / raw-deflate / 单字节 XOR / 按位取反 / 位反转 / 半字节交换（均无 XML 头）。
已知明文（`<?xml version="1.0" ...`）推出的密钥流无 ≤32 周期 → **不是简单重复 XOR**，更像 RC4/流密码或自研滚动密钥（二进制内含完整 OpenSSL：AES/HMAC/SHA 符号）。

→ 需要 Ghidra 反编译 `.xb` 读取路径才能解出 `platform_config`（渠道开关、版本、可能的服务器列表）。

### 8.3 其他命中

```
%supdate_new?name=%s&projectID=%s          热更新请求模板（projectID=PKQ0001）
protocol="%ssignature";                    疑似 JSON 模板中的签名字段
assets/quickgame_sdk/qg_ipconfig.txt       QuickSDK 渠道 IP 配置
assets/supplierconfig.json / com.tencent.open.config.json
```

---

## 9. `.xb` 配置加密已破解 + 全量解密（追加）

### 9.1 算法

`TK_Aescypt::decrypt_stream(char *buf, ulong *len)` @ `0x1134f00`（Ghidra 映射地址 `0x1234f00`）反编译结果：

```c
out[i] = ((buf[i] >> 4) + buf[i] * 0x10) ^ 0x1a;   // 半字节互换，再异或 0x1A
```

名字叫 `Aescypt`（拼写错误，应为 AesCrypt），**实际与 AES 无关**，是单字节双变换。
Python 等价：

```python
dec = lambda d: bytes((((b << 4) | (b >> 4)) & 0xff) ^ 0x1a for b in d)
```

### 9.2 成果

`decoded_xb/` 下已解出全部 **1,033** 个配置（37 MB 文本）：
- 916 个 UTF-8、17 个 GBK（`decoded_xb/xml/**`，`platform_config`、`commonconfig` 等）
- 例：`decoded_xb/xml/chapter/*`（514 个关卡）、`decoded_xb/xml/item/*`（85 个道具表）

### 9.3 `platform_config` 全渠道表（111 行，32 个包名）

字段：`id / name(srcType) / bundlename / isshowauthor / isrxjlw / skipsplash`
（`isrxjlw` = 是否使用"热血精灵王"Logo，即改名后的渠道开关）

```
net.crimoon.pm.a91     net.crimoon.pm.uc      net.crimoon.pm.a360    net.crimoon.pm.dl
net.crimoon.pm.pmdk    net.crimoon.pm.mi      net.crimoon.pm.huawei  net.crimoon.pm.vivo
net.crimoon.pm.nearme.gamecenter              net.crimoon.pm.mz      net.crimoon.pm.sogou
net.crimoon.pm.pps     net.crimoon.pm.sma     net.crimoon.pm.sma1    net.crimoon.pm.a4399
net.crimoon.pm.i4      net.crimoon.pm.itools  net.crimoon.pm.tb      net.crimoon.pm.tt
net.crimoon.pm.a7659   net.crimoon.pm.ewan    net.crimoon.pm.am      net.crimoon.pm.guopan
net.crimoon.pm.pangda  net.crimoon.pm.chongchong                      net.crimoon.pm.x7sy
net.crimoon.pm.an.x7sy net.crimoon.pm.sdk.lenovo
net.crimoon.pm.quickgame / quickgamecps / quickgamezf / quickgamezfcps
```

> 意义：这些就是**发行方（赤月/天象）为各渠道签出的官方包名**。若要拿"原版非魔改"包，按这些包名逐个检索即可，`net.crimoon.pm.a91` / `.uc` / `.a360` 命中率最高（2014–2015 年老渠道）。

### 9.4 协议发送侧（样例）

`TK_GroupData::cs_doublematch_update_lineup` @ `0x1d885ac`：`new SerBuffer` → 逐字段 `WriteUINT*` → `SocketClient` 发送，日志格式串即 `cs__%s:%d`（命令名 + 命令号）。说明封包结构为：
```
[SerBuffer 头] [UINT 字段序列] [可选 string]
```
`SerBuffer` 的 `PreRead*/Skip*` 成对接口用于**先探后读**（长度/版本兼容）。

### 9.5 工具链现状

- Ghidra provider 的 MCP 会话已常驻（`REA_GHIDRA_STARTUP_TIMEOUT_MS=3600000` 生效），首次导入 ~7 分钟，之后单次查询秒级
- 自定义脚本 `/tmp/ghidrascripts/Probe.java` 可复用于批量"字符串→交叉引用→反编译"
- 解密脚本逻辑见 9.1，可直接批量处理任意版本的同族包

---

## 10. 后端技术栈（外部证据，非客户端反编译）

| 系统 | 证据 | 结论 |
|---|---|---|
| 官网 / 运营站 | Wayback 快照 `seer.crimoon.net/index.php?m=content&c=index&a=lists&catid=31`（2016–2021 多次快照） | **PHP**（PHPCMS v9 典型路由） |
| 主站 `crimoon.net` | 归档响应头 `X-Archive-Orig-Server: nginx/1.18.0`，纯静态 | 静态站 |
| **游戏服务器** | 流传的"一键服务端"教程原文：`打开 D:\Pkq_server 文件夹，运行 [1]必装环境（…此软件 otp_win64_17.0 为 64 位版本…）`；目录 `D:\Pkq_server\server\Platform\config\server_list.config` | **Erlang/OTP 17**（`otp_win64_17.0.exe` 为 Erlang 官方 Win 安装包命名），`Platform` 为网关层 |
| 客户端 | `libgame.so`（Cocos2d-x / C++） | C++ |

旁证：协议全大端 + `[u16 len][u8 flag][u16 cmd][body]` + 请求/应答命令号成对（cmd / cmd+1），与 Erlang 二进制默认 `big` 及 `<<Len:16, Flag:8, Cmd:16, Rest/binary>>` 匹配写法高度一致。

> 置信度：中高。`otp_win64_17.0` 是硬证据（Erlang 官方安装包命名，非 Java/PHP 生态产物）；若需 100% 确认，取一份该一键包看是否含 `erts-*/bin`、`*.beam`、`releases/` 即可。
