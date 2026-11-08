# pkq — 《去吧皮卡丘 / 热血精灵王》逆向与自建服务器

一个目录装下全部资料：**逆向工作区**（APK、二进制、数据表、报告）+ **C++ 服务端**（可跑）。

```
pkq/
├── README.md          ← 本文件
├── reverse/           ← 逆向工作区（1.4GB）
│   ├── rxjlw_971_quickgame.apk      目标 APK（v9.7.1 光环版，1.29GB）
│   ├── REPORT.md                    APK 体检报告
│   └── work/
│       ├── libgame_arm64.so         核心 ELF（44MB / 99,344 符号）
│       ├── decoded_xb/              1,033 张解密后的数据表
│       ├── FRAME_FORMAT.md          帧格式结论
│       ├── NATIVE_FINDINGS.md       libgame.so 侦察（11 节）
│       ├── TABLE_INDEX.md           数据表索引
│       └── symbols_demangled.txt    91,993 条符号
└── server/            ← C++ 服务端（68MB）
    ├── HANDOFF.md     ★★ 唯一入口：分工 / 基线 / 当前任务
    ├── PROTOCOL_REAL.md  反编译得到的真实协议（11 节）
    ├── MVP.md            最小可行范围与验收
    ├── ARCHITECTURE.md   架构 + ADR
    ├── ECONOMY.md        经济/养成设计
    ├── protocol.yaml     1,354 条命令契约
    ├── src/ include/ tools/ ghidra-scripts/ artifacts/ .venv/
    └── build/
```

## 快速开始

```bash
cd server
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build -j
./build/pkq-server --port 12380              # 启动（自动读 ../reverse/work/decoded_xb）
python3 tools/vertical_slice.py 12380 tester # 13 项验收断言（非幂等，建议换新账号名）
```

## 当前状态

| 项 | 进度 |
|---|---|
| 帧格式 | ✅ 完全还原且真机验证：`C->S [u16 len][u8 flag][u16 cmd]` / `S->C [u32 len][u8 kind][u16 cmd]` |
| 数据表 | ✅ 1,033 张全部解密（`nibble_swap ^ 0x1A`） |
| 协议契约 | 1,354 条，**81.5% 完整**（命令号 + 请求参数 + 响应字段） |
| 服务端 | ✅ MVP 跑通；另实现**真实 HTTP 登录契约**（同端口 HTTP + 二进制帧） |
| 命令实现 | 14 条真逻辑 + 1,254 条生成桩 |
| 纹理 | ✅ 12,329 张可导出 PNG（掩码驱动，little-endian） |
| 真客户端联调 | ✅ 登录→选服→连接→版本→心跳→`cs_account_login`→建号→选初始精灵→加载链 70+ 命令全应答；❌ 加载项 `0x2ced` 等未补真回包，客户端停在 `loading index 14` 后 |

**新会话从 `server/HANDOFF.md` 开始读**（入口索引），现状看 `server/HANDOFF_NEXT.md`。

## 详细交接

`server/HANDOFF.md` — 入口索引（读什么、基线命令、当前任务、维护规则）；
`server/HANDOFF_NEXT.md` — 现状摘要（§1 现状 / §5 下一步 / §8 环境与坑）。
