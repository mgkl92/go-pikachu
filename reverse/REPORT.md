# 《去吧皮卡丘 / 热血精灵王》光环版 APK 体检报告

样本：`rxjlw_971_quickgame.apk`
生成时间：2026-10-23 · 分析工具：apktool 3.0.3、自写 DEX 字符串解析、strings、keytool、REA `inspect-signature`

---

## 1. 样本基本信息

| 项 | 值 |
|---|---|
| 文件 | `rxjlw_971_quickgame.apk` |
| 大小 | 1,376,761,469 B（1.28 GiB） |
| SHA-256 | `7a6f14a30ed9714fc2cfed8a24e3c9e544aef2874e3eba07ea6ca0aae52f76c6` |
| 包名 | `net.crimoon.pm.quickgame` |
| versionName / versionCode | 9.7.1 / （manifest 未写入导出值，实际 AXML 内为 9.7.1） |
| compileSdk / platformBuild | 23（Android 6.0-2438415） |
| Application 类 | `com.gh.plugin.shell.FakeApplication`（**壳**） |
| 真实 Application | `com.crimoon.common.ProjectTKApp`（meta-data `real_application_name`） |
| 签名方案 | **仅 v1（JAR signing）**，无 APK Signing Block，无 v2/v3 |
| 签名条目 | `META-INF/GH_KEYST.RSA` / `GH_KEYST.SF` |
| 证书主体 | `CN=Henry Tank, OU=LIGHT_GAME, O=LIGHT_GAME, L=GUANGZHOU, ST=GUANGDONG, C=CN` |
| 证书序列号 | `174dcd18`，有效期 2015-04-24 → 2070-01-25，SHA256withRSA / 2048 bit |
| SHA-1 | `C7:2B:29:5C:A5:34:C9:0C:FC:FA:5D:3B:C5:F5:37:A8:96:B5:F5:01` |
| SHA-256 | `76:2B:35:A3:B1:41:00:7C:02:B9:3C:AF:B0:4E:7C:77:FA:BC:E9:7A:56:A4:52:C4:03:F6:67:F0:EC:1E:7B:D3` |

> `GH_KEYST` + `LIGHT_GAME` + 广州 → 光环（广州加兔）重签体系；与被代理发行的赤月/天象签名不是同一张证书。

## 2. 结构概览

- 25,664 个条目；`classes.dex` / `classes2.dex` / `classes3.dex`（3 个，最大 7 MB）
- 26 个原生库，ABI：`arm64-v8a`、`armeabi-v7a`、`armeabi`（无 x86）
- 24,600 个 assets 条目

文件类型分布（前 15）：

| 数量 | 扩展名 | 说明 |
|---|---|---|
| 12,329 | `.ccz` | Cocos2d-x 纹理压缩资源 |
| 7,404 | `.ccbi` | CocosBuilder 界面/动画 |
| 1,741 | `.plist` | 帧动画配置 |
| 1,033 | `.xb` | 词库/表数据 |
| 837 | `.png` / 790 `.atlas` / 692 `.skel` | 图集、Spine 骨骼 |
| 376 | `.xml` | 配置 |
| 0 | `.lua` / `.luac` / `.jsc` | **无脚本资产** |

> 没有 Lua/JS 脚本资源，说明游戏逻辑基本在 `lib/arm64-v8a/libgame.so`（44 MB，Cocos2d-x + C++），逆向重心在原生层。

## 3. 壳与插件层（关键）

manifest 与 assets 暴露了三层叠加：

1. **外层壳**：`android:name="com.gh.plugin.shell.FakeApplication"`，配套 `assets/ghplugin/`
   - `gh_config`（1,374 B，混淆配置；单字节 XOR 0x70 可得到近 ASCII 明文，属弱混淆）
   - `loader/com.gh.plugin.loader.apk`
   - `main/com.gh.plugin.main.apk`（12 MB，1,322 条目，内含 `classes.dex`、`libacc.so` arm64/armv7/x86、自有 `META-INF/CERT.RSA`）
   - `signkiller/`（签名校验绕过组件）
   - `image/`（悬浮窗图标）
2. **游戏本体**：`com.crimoon.common.ProjectTKApp`，`PROJECT_ID=PKQ0001`
3. **加固壳**：`lib39285EFA.so`（arm64/v7a/armeabi 三份）+ `assets/39285EFA.dex`（71 KB 落地 payload）

光环侧标识：`gh_id=5551df15fc1a6fa45f8b45b6`、`gh_version=gh1673330938`。

## 4. 权限（76 条，含重复）

高危/敏感项：

| 类别 | 权限 |
|---|---|
| 短信 | `SEND_SMS` |
| 电话/设备 | `READ_PHONE_STATE`（重复 7 次） |
| 摄像头/麦克风 | `CAMERA`、`RECORD_AUDIO` |
| 存储 | `READ/WRITE_EXTERNAL_STORAGE`、`WRITE_MEDIA_STORAGE` |
| 安装 | `INSTALL_PACKAGES`、`REQUEST_INSTALL_PACKAGES`（**自行装包**能力） |
| 悬浮窗/系统 | `SYSTEM_ALERT_WINDOW`（重复 5 次）、`SYSTEM_OVERLAY_WINDOW`、`WRITE_SETTINGS` |

`INSTALL_PACKAGES` + `REQUEST_INSTALL_PACKAGES` + `SYSTEM_ALERT_WINDOW` 与"游戏盒/加速器"型外壳的行为一致（静默装包、悬浮控件）。

## 5. 组件

activity 64 / service 13 / receiver 5 / provider 5；`android:exported="true"` 数量 **0**（全部未导出，攻击面较小，但导出的 provider 走 authorities 授权）。

`meta-data` 要点：`com.baidu.lbsapi.API_KEY=cI81Nut9...`、`QKproductCode=QK007`、`com.qk.plugin.customservice.productCode=QK5375...`、`QQ_APP_ID/WX_APP_ID=QK0`（未配置的空模板）。

## 6. 三方 SDK 名录（按 DEX 类名统计）

| 命中数 | 组件 | 备注 |
|---|---|---|
| 1780 | RxJava | 基础框架 |
| 791 | QuickSDK | 渠道聚合（`quickgame.sdk.quicksdk.net`） |
| 614 | TapTap TDS | TapTap 账号/服务 |
| 580 | 爱奇艺渠道 SDK | `passport.iqiyi.com`（43 次引用，渠道登录） |
| 568 | Glide | 图片加载 |
| 513 | 运营商一键登录 | `com.mobile.auth` |
| 339 | 微信 SDK | 登录/支付 |
| 263 | 阿里系（fastjson 等） | — |
| 248 | TapTap SDK | `openapi.taptap.com` |
| 237 | 支付宝 SDK | `mclient/wappaygw.alipay.com` |
| 219 | 字节 AppLog | `*.snssdk.com`、`*.ctobsnssdk.com` |
| 201 | xUtils | 网络/ORM |
| 168 | 移动认证（CMIC） | `cmpassport.com` |
| 129 | QQ 互联 | `open.t.qq.com`、`qzs.qq.com` |
| 96 | 现在支付 | `pay.ipaynow.cn` |
| 90 | EasyFloat | 悬浮窗（加速器 UI） |
| 80 | 赤月游戏本体 | `com.crimoon.*` |
| 55 | OAID/MSA | `com.bun.miitmdid` |
| 38 | Cocos2d-x | 引擎 |
| 4 | 光环插件壳 | `com.gh.plugin.*`（主要逻辑在插件 APK 内） |

## 7. 域名清单

**游戏服务端（赤月自有，`crimoon.net`，10 个）**
```
pmdownload.crimoon.net   pmcheck.crimoon.net     pmhlcheck.crimoon.net
pmpush.crimoon.net       pm101.crimoon.net       pmpay.crimoon.net
pmzf.crimoon.net         pmzfpay.crimoon.net     pmhllogin.crimoon.net
pmapp140.crimoon.net
```

**支付（24）**：`mclient.alipay.com`、`wappaygw.alipay.com`、`d.alipay.com`、`wx.tenpay.com`、`pay.ipaynow.cn`、`paygate-yf.meituan.com`、`e.189.cn`（天翼）、`*.cmpassport.com`（移动）、`pay.payfubao.com`

**渠道/登录（64）**：`passport.iqiyi.com`(43)、`open.t.qq.com`(12)、`qzs.qq.com`、`openmobile.qq.com`、`opencloud.wostore.cn`、`openapi.taptap.com`、`openapi.tap.io`、`*.quicksdk.net`、`www.9buff.com`

**统计/广告（8）**：`log/applog/rtapplog/rtlog/ichannel.snssdk.com`、`toblog/tobapplog/success.ctobsnssdk.com`

**地图/设备（7）**：`loc.map.baidu.com`、`timgsa.baidu.com`、`eco.taobao.com`、`id6.me`（移动一键登录）

## 8. 结论与逆向切入点

1. 这是一份 **光环加速版**（外层 `gh.plugin` 壳 + `GH_KEYST` 重签），游戏本体被封装在内层，真正入口是 `com.crimoon.common.ProjectTKApp`。
2. 三层叠加：光环壳 → 加固壳（`lib39285EFA`）→ Cocos2d-x 原生游戏（`libgame.so` 44 MB）。**先把 `libgame.so` 从 APK 中抽出即可静态分析**，不必先脱壳（游戏逻辑与壳分离）。
3. 网络协议线索集中在 `libgame.so` 与 `com.crimoon.*` 类中的 `*.crimoon.net` 十个服务端域名；登录/支付走 QuickSDK + 渠道 SDK。
4. 光环插件本身是独立可分析目标：`assets/ghplugin/main/com.gh.plugin.main.apk`（自带签名、`libacc.so`、`signkiller/`），适合研究"加速/自动化"如何注入游戏进程。
5. 签名只有 v1，且是第三方重签——**不能代表发行方原签名**；若后续要做"原版对照"，需另取 `net.crimoon.pm` 其他渠道包比对证书指纹。
