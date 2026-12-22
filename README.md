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
    ├── HANDOFF.md     ★★ 唯一入口：现状 / 基线 / 环境 / 文档索引
    ├── PLAN_B.md        路线图与收口状态
    ├── ARM64_CHECKLIST.md 原 UI 验收与不可达证据
    ├── M7_PERSISTENCE.md 持久化规格（唯一权威）
    ├── M*.md            各模块协议规格
    ├── PROTOCOL_REAL.md 反编译得到的真实协议
    ├── protocol.yaml    1,354 条命令契约
    └── src/ include/ tools/ artifacts/ build/
```

## 快速开始

```bash
cd server
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build -j
./build/pkq-server --port 12380
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
```

协议/持久化验证与 arm64 联调命令、端口和环境约束统一见 `server/HANDOFF.md` §2–§4。
测试脚本拒绝在 12381 原服务上运行，请使用临时端口与临时数据库。

## 当前状态（2026-12-22）

- C++20 + SQLite 服务端，schema **v52**，构建 / `--self-test` / `ctest` 全绿。
- `vertical_slice.py` **418 PASS ×2**；`persistence_check.py` **266 PASS**（含 SIGKILL、
  重启与旧库迁移）；`stub_report.py --no-log` 为 **259 implemented / 997 stubs**。
- B 档路线已收口：已通过协议与真机 arm64 原 UI 验收的模块见 `server/HANDOFF.md` §1；
  不可达/客户端阻塞项（`0x5145`、110 联系GM、M36 王者争霸、M40 StoneWar 滚动崩溃等）
  均已在 `server/ARM64_CHECKLIST.md` 留证，不记完成。
- 剩余 997 条协议桩仅登记，不批量实施；新切片按“可达确认 → 协议/持久化断言 →
  arm64 原 UI 验收 → 文档同步”的流程推进。

## 详细交接

**新会话从 `server/HANDOFF.md` 开始读**（唯一入口：现状、基线、环境、文档索引、坑与规则）。
