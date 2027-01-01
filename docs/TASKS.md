# 实现任务拆分与代码评审规范

> 关联文档：[PRD.md](./PRD.md)（产品需求与 FR 编号）、[CODING_STANDARDS.md](./CODING_STANDARDS.md)（Google C++ 规范落地）。  
> 目标：把实现切成边界固定、可独立测试、单 PR 可在 20～40 分钟内审完的小任务。

---

## 1. 不可违反的任务执行规则

### 1.1 PR 规模与改动范围红线

| 规则 | 硬指标 / 执行方式 |
|---|---|
| 手写生产代码规模 | **目标 ≤ 400 行，硬上限 600 行**（含 C++ `.h/.cc` 或 TS `.ts`，不含纯注释和空行可略宽但按 diff 计） |
| 测试代码 | 单独成组统计，但单个测试文件建议 ≤ 300 行；测试特别多时拆成 `*_part1_test.cc` 或独立测试任务 |
| 生成代码 / 转换后的资产 | **绝不与手写业务代码混在同一个 PR**。`ui.json`、PNG、生成 loader、生成 cmd 常量单独提“资产/生成代码 PR”（或进资源仓/构建产物），并在 PR 描述写明生成命令与输入 hash，Reviewer 只抽查 + 跑生成确定性校验 |
| 目录白名单 | 每个任务卡写明允许改动的路径。除任务卡预先声明的集成点（如 `manifest.cc` 只准加一行注册）外，**改到白名单外的文件一律打回** |
| 接口先行（Interface-First） | 涉及新跨模块接口或新模块对外接口时，先提一个**只改 `.h` / `.ts` 接口声明 + 注释**的 PR（≤ 150 行），接口评审通过后再提实现 PR |
| 禁止顺手改动 | 不顺手格式化无关文件、不顺手改旧仓库无关命名、不顺手升级无关依赖。基线格式化只作用于本 PR 新增/修改的文件 |
| 一个 PR 一个里程碑状态 | 合入后主干必须立即可构建、测试全绿，且该模块可通过 feature flag 关闭；禁止“合入半个功能导致主干起不来” |

### 1.2 测试基线与提交规范

1. **改代码前先跑基线**：开工前在干净分支跑本任务指定的基线命令，确认全绿再写代码；如果起点就是红的，先停下报告基线问题，不在坏基线上叠新功能。
2. **改完再跑一遍**：除本任务新增测试外，相关回归测试全部重跑；C++ 改动额外跑 ASan+UBSan 构建测试。
3. **测试必须能抓错**：交付说明里写清“新增测试断言了什么”，关键逻辑在实现前写测试并确认先失败（或临时改错实现确认测试变红），杜绝 `EXPECT_TRUE(true)` 式假测试。
4. **提交信息（英文）**：遵循 Conventional Commits，标题一行 ≤ 72 字符且不带句号；空一行后写 `- ` 开头的英文要点总结改了什么、为什么；每次提交只对应一个任务 ID（在正文里注明 `Task: N-xx`）。
5. **分支与并行**：
   - 同一时刻并行任务最多 **2～3 个**，且它们的改动白名单**不能相交**；
   - 凡是要改公共头文件（`router.h`、`feature_context.h`、`byte_reader.h` 等）的接口调整，必须先单独合并一个小接口 PR，其他并行任务再 rebase，禁止两个任务同时改同一个公共头文件。

### 1.3 标准任务卡格式（新增未列出的细分任务时必须按此补写）

> - **任务 ID / 关联 FR**：
> - **目标与非目标**：本 PR 做什么，明确不做什么；
> - **前置依赖**：哪些任务必须先合入；
> - **允许改动路径**：精确到目录/文件名，列出唯一允许的公共集成点；
> - **接口 / 表结构摘要**：新增的类型签名、命令号或 SQL DDL 核心字段；
> - **验收标准**：可执行测试命令 + 预期行为（正常/边界/畸形输入）；
> - **行数预算**：手写生产代码行数上限。

---

## 2. 目标工程目录与构建约定

工程根目录（`<root>/`）统一包含 `server/`、`client/`、`tools/`、`scripts/`、`deploy/` 与 `docs/`。所有实现代码与离线工具均在该目录结构内编写，代码库内不存放运行时注入脚本、二进制补丁或反编译代码文件。

```text
<root>/                        # 仓库根目录
├── README.md  .clang-format  .gitignore
├── docs/
│   ├── PRD.md  TASKS.md  CODING_STANDARDS.md   # 本基线三件套
│   └── modules/               # 后续各模块准入卡与规格摘要（每个 ≤ 200 行）
├── server/                    # C++20 服务端（独立 CMake 工程，Google 风格 .h/.cc）
│   ├── CMakeLists.txt  CMakePresets.json  .clang-format  .clang-tidy
│   ├── src/
│   │   ├── base/              # Result<T>, Status, Clock, UInt128
│   │   ├── wire/              # byte_reader, byte_writer, frame
│   │   ├── net/               # Asio/Beast tcp/http/ws/listener（唯一 include boost 的地方）
│   │   ├── session/           # session, registry, rate_limit
│   │   ├── storage/           # sqlite_db, statement, transaction, module_migration
│   │   ├── config/            # server_config (toml++), feature_flags
│   │   ├── tables/            # table_snapshot, table_registry, generated/
│   │   ├── protocol/          # cmd.h(generated), router, outbox
│   │   ├── domain/            # 跨模块值类型与领域事件定义（零 IO/DB）
│   │   ├── battle/            # 独立静态库 pkqgo_battle（不链 net/storage）
│   │   ├── modules/
│   │   │   ├── manifest.cc    # 唯一显式模块装配清单（每个模块只允许在这里加一行）
│   │   │   └── <feature>/     # module, model, repository, codec, service, handler
│   │   ├── admin/             # healthz, metrics, backup, gm
│   │   └── main.cc
│   └── tests/
│       ├── unit/              # GoogleTest
│       ├── e2e/               # Python 黑盒（随机端口 + 临时 DB + 真 socket/WS）
│       └── fuzz/              # libFuzzer + seeds/
├── tools/
│   ├── tables/                # Python .xb 解密/编码归一/校验/生成 loader
│   ├── assets/                # Python ccz/plist/ccbi/spine/atlas 转换与闭包工具
│   └── ci/                    # PR 行数门禁、跨模块 include/import 扫描
├── scripts/                   # 基线测试/fuzz/压测脚本
├── deploy/                    # 反代与部署示例配置
└── client/                    # Cocos Creator 3.8 + pnpm workspace (TypeScript strict)
    ├── packages/              # wire, protocol, core, ui-runtime, battle-view
    ├── features/              # <feature>/{index.ts,net.ts,state.ts,model.ts,panels/}
    └── apps/                  # web, android, minigame（只放构建参数和平台入口）
```

**白名单路径前缀约定**：下文任务白名单中的 `src/...` 与 `tests/unit/...` 均相对于 `server/`（因此 `src/modules/...` 即 `server/src/modules/...`）；不带 `server/` 前缀的 `tests/e2e/test_<m>.py` 指 `server/tests/e2e/test_<m>.py`；`tools/...`、`scripts/...`、`deploy/...` 均相对于仓库根目录；`client/...` 相对于仓库根目录的 `client/`。

---

## 3. 服务端标准模块五连 PR 模板

每个 C++ 玩法模块都必须拆成下面五种独立 PR（模块大时，同一种 PR 按消息子集再拆成 C1/C2、D1/D2）：

| 阶段 | 内容 | 允许改动路径 | 绝对不做 |
|---|---|---|---|
| **PR-A：Schema + Repo** | 本模块独立版本迁移函数、建表 DDL、行结构体、Repository 接口与 SQLite 实现 | `server/src/modules/<m>/repository.*`, `schema.*` + 对应迁移单测 | 不写业务规则，不碰 `handler`，不改其他模块的表 |
| **PR-B：纯领域 Model** | 状态校验、计算规则、不变式（能否升级/扣料是否够/目标合法性） | `server/src/modules/<m>/model.*` + 单测 | 不 `#include` SQLite、socket、router；不直接写库 |
| **PR-C：Wire Codec** | 请求/应答/推送结构体与显式 `Read`/`Write` 函数，golden hex 测试 | `server/src/modules/<m>/codec.*` + 单测 + `tests/fixtures/<m>/` hex 文件 | 不调业务逻辑；不用未审计的扁平 `protocol.yaml` 自动生成 |
| **PR-D：Service + Handler 接入** | 事务包裹 Repo+Model，Outbox 排序（pre-push → reply），注册路由，`manifest.cc` 加一行，feature flag 接线 | `service.*`, `handler.*`, `module.*` + `manifest.cc`（仅 1 行）+ 单测 | 不在 commit 前发送推送；不做跨模块私有 include |
| **PR-E：黑盒与故障测试** | Python 真实 socket/WS 测试：正常链路、非法包拒绝、重复请求、重启保留、SIGKILL 保留、开关关闭后行为 | `server/tests/e2e/test_<m>.py` + 测试数据 fixture | 不为让测试通过而改业务代码（发现 bug 另提小 bugfix PR） |

> **Review 顺序建议**：Reviewer 对复杂模块可在 PR-A 前加一个 **PR-0 接口评审**（只提 `model.h`/`codec` 结构声明和本模块命令表 Markdown 摘要，≤ 120 行）。

---

## 4. 分阶段任务明细

### 阶段 P0：范围冻结、CI 门禁与工程骨架

| ID | 任务目标与内容 | 改动白名单 | 验收标准 | 依赖 | 预算 |
|---|---|---|---|---|---|
| `P0-01` | 关联 FR-001/FR-080：编写首期界面闭包统计脚本（§3.5）：输入 `config/feature_scope.toml` 的开放功能入口，递归扫描 CCBFile/Spine/plist/协议引用并按 S/M/L 分级，反向校验引用命令不在排除集内 | `tools/assets/closure_report.py`、测试样本 fixture | 输出确定性的 `FEATURE_UI_CLOSURE.json` 与 Markdown 摘要；向输入中注入一个排除命令（如 `0x2987`）时脚本非 0 退出并报错 | — | ≤ 400 行 Python |
| `P0-02` | 将 PRD §3.2/§3.4 功能范围固化为机器可读配置 `config/feature_scope.toml`（开放模块 ID、function type、启用的代表协议列表、默认关闭的待验证模块） | `config/feature_scope.toml` + `tools/ci/validate_scope.py` | 校验脚本确认开放清单中无排除协议号（`0x2987` 等）、无重复模块 ID；功能模块数与 PRD §3.2 表一致 | — | ≤ 200 行 |
| `P0-03` | 关联 FR-002：从零创建 `server/` 干净骨架：`CMakeLists.txt`（C++20）、`CMakePresets.json`（debug/release/asan）、`server/.clang-format`（根目录同款 80 列 Google 配置）、`.clang-tidy`、GoogleTest 与最小 `main.cc`（只打印版本号） | `server/CMakeLists.txt`、`server/CMakePresets.json`、`server/.clang-format`、`server/.clang-tidy`、`server/src/main.cc`、`server/tests/unit/` | `cmake --preset debug && cmake --build --preset debug && ctest --test-dir build/debug` 全绿；`./server/build/debug/pkqgo-server --version` 正常输出；`clang-format --dry-run --Werror` 通过 | — | ≤ 150 行 |
| `P0-04` | CI 门禁脚本：PR diff 手写生产代码行数上限检查（默认 600 硬上限，排除生成目录与 lock 文件） | `tools/ci/check_pr_size.py` + 自测 | 构造 650 行生产代码 diff 脚本退出非 0；650 行测试/生成代码按规则放行 | `P0-03` | ≤ 200 行 |
| `P0-05` | CI 依赖边界检查：扫描 C++ 跨模块私有 include、客户端跨 feature 私有 import、纯逻辑包 `import 'cc'` | `tools/ci/check_boundaries.py` + 测试样例 | 对故意违规的样例目录全部报错并给文件行号；当前工程零误报 | `P0-03` | ≤ 250 行 |
| `P0-06` | 客户端 monorepo 与 Cocos Creator 3.8 工程骨架，固定引擎版本、pnpm workspace、ESLint/Prettier/Vitest | `client/` 顶层配置、`client/apps/*` 初始场景 | Web 预览、Android 原生工程编译、微信小游戏目录生成三条构建命令均可跑通（初始只显示一张占位场景） | — | ≤ 250 行配置/TS |
| `P0-07` | 本地与 CI 基线运行脚本（Linux/Mac）：一键跑 C++ ctest + Python 黑盒 + TS Vitest，输出统一退出码 | `scripts/test_all.sh`（或 Python 等价脚本）、CI workflow | 干净环境按 README 一条命令跑完全部基线并返回 0；任一子项失败整体非 0 | `P0-03`、`P0-06` | ≤ 150 行 |

---

### 阶段 P1：C++ 基础库、SQLite 存储、网络传输与路由底座

> 对应需求：`FR-010`、`FR-020`、`FR-030`、`FR-130`。所有 PR 改完都要跑 `ctest` + ASan/UBSan。

| ID | 任务目标与内容 | 改动白名单 | 验收标准 | 依赖 | 预算 |
|---|---|---|---|---|---|
| `N-01` | 关联 FR-020/030：实现轻量 `Status` 与 `Result<T>`（`std::variant<T, Status>`，零异常）及基础 `ErrorCode` 枚举 | `src/base/result.h`、`tests/unit/result_test.cc`、`CMakeLists.txt`、`docs/CODING_STANDARDS.md`、`docs/TASKS.md` | 正常值、移动值、`Result<std::unique_ptr<T>>`、错误码透传单测通过；不抛异常；失败分支只接受非 ok `Status`（ok 属内部 bug） | `P0-03` | ≤ 120 行 |
| `N-02` | 关联 FR-020：`ByteReader` 基础部分（`ok()` 粘性错误、`ReadU8/16/32/64`、`Skip`、剩余字节数） | `src/wire/byte_reader.h/.cc`、`byte_reader_test.cc`、`CMakeLists.txt`、`docs/TASKS.md` | 大端正确；截断后所有后续读取安全返回 0 且 `pos` 不越界；测试含逐字节截断参数化用例 | `N-01` | ≤ 180 行 |
| `N-03` | 关联 FR-020：补齐 `ByteReader` 的 `ReadU128`、`ReadStringBigEndian`（`string_view` 零拷贝）、`PeekU8`、`ReadCount`（校验最小元素字节数与硬上限） | `src/base/uint128.h`、`src/wire/byte_reader.h/.cc`（仅增量方法）、测试文件、`docs/TASKS.md` | `u128` 高低 64 位无精度丢失；畸形超大 count（如 `0xFFFF` 配 4 字节余量）立即置错；peek 不移动游标 | `N-02` | ≤ 180 行 |
| `N-04` | 关联 FR-020：`ByteWriter`（写原语、`u128`、`[u16 len]` 字符串、预分配 reserve、`TakeBytes`） | `src/wire/byte_writer.h/.cc`、测试文件、`CMakeLists.txt`、`docs/TASKS.md` | 写超长字符串（>65535 字节）返回失败状态；与 `ByteReader` 往返一致；固定 hex golden 对拍通过 | `N-03` | ≤ 200 行 |
| `N-05` | 关联 FR-020：双向帧编码/解码器（C→S `u16` 头、S→C `u32` 头、`kind==0` 明文；非 0 `kind` 明确拒绝）与 TCP 流式 `FrameDecoder`（处理半包/粘包/单帧上限） | `src/wire/frame.h/.cc`、测试文件、`CMakeLists.txt`、`docs/TASKS.md` | 1 字节 1 字节喂入、一次喂 100 帧、头跨边界三种方式结果完全一致；`len` 小于头长或超上限时不分配大内存直接报错 | `N-04` | ≤ 300 行 |
| `N-06` | 关联 FR-030：SQLite 薄 RAII `DbConnection` 与 `Statement`（打开时设 WAL/`foreign_keys`/`busy_timeout`，编译 `SQLITE_DQS=0`） | `src/storage/sqlite_db.h/.cc`、CMake 链接 sqlite、`tests/unit/sqlite_db_test.cc` | 临时文件 DB 建表/预编译绑定/step/报错返回 `Status`；中途析构自动 finalize；外键约束生效 | `N-01`、`P0-03` | ≤ 300 行 |
| `N-07` | 关联 FR-030：`Transaction`（RAII rollback/commit）与 `module_schema_version` 模块独立迁移器 | `src/storage/transaction.h/.cc`、`module_migration.h/.cc`、测试文件 | 两模块各自迁移互不抢版本号；版本重复/跳号拒绝启动；DB 版本高于代码拒绝；commit 后析构不再回滚 | `N-06` | ≤ 320 行 |
| `N-08` | 关联 FR-010：`toml++` 解析 `ServerConfig`（监听地址/端口、legacy TCP 开关、DB 路径、feature_flags、超时与限流参数） | `src/config/server_config.h/.cc`、示例 `config/server.example.toml`、测试 | 合法样例解析正确；缺字段用安全默认值；非法端口/负超时报错并指明字段名 | `N-01` | ≤ 250 行 |
| `N-09` | 关联 FR-130：`spdlog` 日志封装（控制台 + 10MB×5 轮转）与凭证脱敏辅助函数（`RedactSecret`） | `src/base/logger.h/.cc`、`tests/unit/logger_test.cc` | 日志行含时间/级别/消息；含测试 password/token 模式文本不落盘 | `P0-03` | ≤ 180 行 |
| `N-10` | 关联 FR-010：Asio IO 线程池与 Beast HTTP 服务骨架（监听、`/healthz`、未知路径 404、连接读写超时） | `src/net/io_runtime.h/.cc`、`src/net/http_server.h/.cc`、测试 | 启动后 curl `/healthz` 返回 200 JSON；2 秒无数据慢连接被超时回收；并发 20 请求全成功 | `N-08`、`N-09` | ≤ 350 行 |
| `N-11` | 关联 FR-010：HTTP JSON 路由表（注册 path→handler）与安全 JSON 解析封装（禁异常解析） | `src/net/json_router.h/.cc`、测试 | 畸形 JSON body 返回 400 不抛异常不崩；响应统一 `{error_code,...}` 或业务 JSON；Content-Type 正确 | `N-10` | ≤ 220 行 |
| `N-12` | 关联 FR-010：Beast WebSocket 升级与 Binary Message 收发（仅接受 Binary、单消息 = 单帧、大小上限、close 帧透传关闭原因） | `src/net/ws_session.h/.cc`、测试 | 文本帧/超限帧被拒并正常 close；二进制帧原样交给回调；客户端主动断开回调只触发一次 | `N-10`、`N-05` | ≤ 350 行 |
| `N-13` | 关联 FR-010：可选 legacy TCP 监听器（接 `FrameDecoder` 拆流） | `src/net/tcp_listener.h/.cc`、测试 | 对 legacy 端口写入拆成 3 段的 C→S 帧，回调恰好收到 1 个完整帧；关闭连接释放缓冲 | `N-05`、`N-10` | ≤ 250 行 |
| `N-14` | 关联 FR-010/040：`Session` 与 `SessionRegistry`（`session_id`、`conn_epoch`、未认证/已认证/已选角状态、asio `strand` 投递出站、关闭幂等） | `src/session/session.h/.cc`、`session_registry.h/.cc`、测试 | 同账号绑定新 session 时旧 session 被标记 kick；旧 epoch 出站包被丢弃；异步回调使用 `weak_from_this` 无悬垂（TSan/ASan 通过） | `N-12` | ≤ 350 行 |
| `N-15` | 关联 FR-010：每会话有界发送队列与背压策略（帧数/字节数上限、非关键可合并推送类型标记、关键溢出断开回调） | `src/session/outbound_queue.h/.cc`、接入 `Session`、测试 | 模拟写阻塞时队列达到上限触发拒绝策略；普通帧与合并推送分类行为符合规格 | `N-14` | ≤ 250 行 |
| `N-16` | 关联 FR-010/030：单逻辑线程事件循环（MPSC 任务队列 + 条件变量唤醒，IO 线程只投递不可变事件） | `src/base/event_loop.h/.cc`、测试 | 多 IO 线程并发投递 10,000 个任务全部由唯一逻辑线程 ID 串行执行且顺序按队列 FIFO 单生产者保序 | `N-14` | ≤ 200 行 |
| `N-17` | 关联 FR-010：最小堆定时器队列与取消 token（挂在逻辑循环上，支持按 module 批量取消） | `src/base/timer_scheduler.h/.cc`、测试 | 虚拟/短真实时间下按到期顺序触发；模块禁用批量取消后不再触发任何该模块回调 | `N-16` | ≤ 220 行 |
| `N-18` | 关联 FR-010：优雅停机流程（SIGINT/SIGTERM → 关 listener → 停收新任务 → 限时 drain → SQLite checkpoint → 退出码 0） | `src/net/io_runtime.*` 增量、`src/main.cc` | 启动后打 SIGTERM 进程在 5 秒内退出 0；停机瞬间进行中的写事务已提交且重开 DB 无丢数 | `N-16`、`N-17` | ≤ 200 行 |
| `N-19` | 关联 FR-020：`CommandRouter`（请求 cmd → handler 注册，启动查重失败即拒绝启动；未注册命令丢弃并累计指标） | `src/protocol/router.h/.cc`、`cmd.h` 占位约定、测试 | 重复 cmd 注册返回错误；未注册 cmd 不调用任何 handler、不回假包、`unhandled_cmd_total` +1 | `N-16` | ≤ 220 行 |
| `N-20` | 关联 FR-030：`Outbox`（命令级出站帧收集器，保持 pre-push 与 reply 严格顺序，仅在显式 `FlushAfterCommit()` 时投递） | `src/protocol/outbox.h/.cc`、测试 | 事务未提交时 Session 收不到任何帧；调用 flush 后按加入顺序发送；rollback 时清空 outbox | `N-14` | ≤ 140 行 |
| `N-21` | 关联 FR-020/安全：libFuzzer 目标（帧流解码器、参数化随机消息 `ByteReader` 读取）+ seed corpus + 本地 30 秒 fuzz 脚本 | `tests/fuzz/`、`scripts/run_fuzz.sh` | ASan+UBSan 下连续跑 30 秒 0 crash、0 OOM、0 timeout；语料库入仓 | `N-05`、`N-19` | ≤ 150 行 |
| `N-22` | 关联 FR-130：Prometheus 文本指标生成器（纯函数：连接数、活跃会话、unhandled cmd、协议错误、模块开关列表） | `src/admin/metrics.h/.cc`、测试 | 输出格式符合 Prometheus  exposition 文本规范（合法 label、计数器单调）；并发读取在逻辑线程快照下安全 | `N-10`、`N-19` | ≤ 200 行 |
| `N-23` | C++ 与 TS 跨语言字节 Golden 对拍基线（Python 生成固定向量文件，C++ gtest 与后续 TS Vitest 读同一文件） | `tests/fixtures/wire_vectors.json`、`tests/fixtures/generate_wire_vectors.py`、C++ 测试读取器 | C++ 编码结果与文件内 hex 完全一致；解码结果与字段一致 | `N-05` | ≤ 100 行 |

---

### 阶段 P2：离线配表管线与运行时原子热更

> 对应需求：`FR-050`。原则：解密/转码/校验全部在 Python 离线完成，C++ 运行时只读干净表文件。

| ID | 任务目标与内容 | 改动白名单 | 验收标准 | 依赖 | 预算 |
|---|---|---|---|---|---|
| `CFG-01` | `.xb` 离线解密（半字节互换 + `^0x1A`）与编码归一（UTF-8 / GBK → UTF-8）CLI，输出到指定目录不改原文件 | `tools/tables/decode_xb.py`、测试样本 | 对 3 张已知 GBK 表和 5 张 UTF-8 表解码后与权威样本 diff 一致；重复运行 SHA-256 不变 | — | ≤ 200 行 Python |
| `CFG-02` | XML/TSV 通用解析器与表级 Schema 校验框架（Pydantic 或手写严格 dataclass 校验，报错精确到 `table/row_id/field`） | `tools/tables/table_spec.py` | 缺必填字段、非法整数、负数货币等错误均报告具体表/行/字段；输出 JSON 报告 | `CFG-01` | ≤ 300 行 Python |
| `CFG-03` | 第一批核心表 Schema：物品 `item`、精灵基础 `general`/`supergeneral`、等级曲线 `role_level_exp`（范围先覆盖 A 核心引用 ID） | `tools/tables/specs/core_ger_item.py`、测试 | 解码后的真实配表全部通过校验；篡改 3 个样本字段测试必失败 | `CFG-02` | ≤ 350 行 |
| `CFG-04` | 第二批核心表 Schema：奖励组 `reward`、章节/关卡基础表、`functions`/`function_rule` 入口字段 | `tools/tables/specs/core_stage_entry.py`、测试 | 真实配表通过校验；奖励引用不存在 item 时报告跨表悬空引用 | `CFG-02` | ≤ 350 行 |
| `CFG-05` | C++ Row struct 与只读加载器代码生成器（输入 Schema + 排序后的 TSV，输出 `.h/.cc`） | `tools/tables/gen_cpp_loader.py` | 连续运行两次生成文件字节一致；生成代码符合 Google 规范且 `clang-format` 检查通过 | `CFG-03`、`N-01` | ≤ 300 行 Python |
| `CFG-06` | C++ `TableSnapshot`（不可变 map 索引）与 `TableRegistry` 原子快照读取接口（`Current() -> shared_ptr<const TableSnapshot>`） | `src/tables/table_snapshot.h/.cc`、`table_registry.h/.cc`、测试 | 并发 8 线程读 + 主线程替换快照 10,000 次在 TSan 下零数据竞争；读端拿到的一致快照内索引完整 | `N-07` | ≤ 250 行 |
| `CFG-07` | 配表热更流程：后台加载新表 → 跨表引用校验 → 原子替换；失败保留旧表并打错误日志 | `src/tables/table_registry.h/.cc` 增量、测试 | 制造引用悬空的新表热更返回失败且 `Current()` 指针不变；合法新表热更后新请求读到新值 | `CFG-06` | ≤ 220 行 |
| `CFG-08` | 服务端启动加载配表与 `--check-config` CLI 模式（只校验配置+配表后退出） | `src/main.cc`（仅启动流程段）、`src/tables/load_all.h/.cc` | 缺少核心表时启动退出码非 0；`--check-config` 对合法目录退出 0、非法表退出 1 并打印原因 | `CFG-05`、`CFG-07` | ≤ 180 行 |

---

### 阶段 P3：账号鉴权、安全会话与角色/主城主链路

> 对应需求：`FR-040`、`FR-060`（role/home 部分）、`FR-010`。默认对齐原版帧格式，登录外围用 HTTPS/HTTP JSON 签发 token/ticket。

| ID | 任务目标与内容 | 改动白名单 | 验收标准 | 依赖 | 预算 |
|---|---|---|---|---|---|
| `AUTH-01` | `account` 模块迁移 v1（账号、身份标识、credential、token 表）与 `AccountRepository` 增查接口 | `src/modules/account/schema.*`、`repository.*`、单测 | 唯一约束（规范化邮箱）冲突返回明确错误码；密码哈希字段可写读；迁移重复执行无副作用 | `N-07` | ≤ 320 行 |
| `AUTH-02` | libsodium Argon2id 哈希/校验封装与固定伪哈希校验函数（抹平未知邮箱时序） | `src/base/password.h/.cc`、单测 | 正确密码通过、错误密码拒绝、哈希串不含明文；伪哈希耗时量级与真哈希相当（断言只测不崩与返回失败） | `N-01` | ≤ 140 行 |
| `AUTH-03` | CSPRNG token 生成、Base64URL 编解码、SHA-256 摘要纯函数（token 不落明文进库） | `src/base/token.h/.cc`、单测 | 连续生成 1,000 个 token 无重复；库内存的摘要反推不出明文；编解码往返一致 | `N-01` | ≤ 140 行 |
| `AUTH-04` | 内存滑动窗口限流器（key 维度、`max/period` 参数、可注入 `Clock` 接口） | `src/session/rate_limit.h/.cc`、单测 | 窗口内第 N 次允许、第 N+1 次拒绝；推进虚拟时钟跨窗口后恢复；内存 key 定期清理不无限增长 | `N-01` | ≤ 180 行 |
| `AUTH-05` | Token 仓储与生命周期逻辑（签发、30 天固定截止、resume 旋转保持原截止、SHA-256 摘要查找、吊销） | `src/modules/account/token_store.h/.cc`、单测 | resume 后旧 token 立即失效、新 token 可用且过期时间不变；过期 token 拒绝；过期记录清理可执行 | `AUTH-01`、`AUTH-03` | ≤ 280 行 |
| `AUTH-06` | 邮箱密码注册逻辑（trim/小写规范化、密码 8～128 字节、配置开关 `allow_open_registration`） | `src/modules/account/service.h/.cc`（注册部分）+ 单测 | 开关关闭返回指定错误码；开关开启直接建号发 token；重复邮箱返回统一口径错误；SQL 事务原子建账号+身份 | `AUTH-05`、`AUTH-02` | ≤ 260 行 |
| `AUTH-07` | 邮箱验证码状态机（存 BLAKE2b/SHA-256 摘要、TTL、重发间隔、最大尝试次数、单次使用） | `src/modules/account/verification.*`、单测（内存存储接口） | 错 5 次作废；30 分钟过期；60 秒内重发被限流；验证成功后立即消费不可重用 | `N-07` | ≤ 280 行 |
| `AUTH-08` | SMTP 邮件发送适配器（同步短超时或本地调试写文件模式，禁止打印明文验证码到日志） | `src/modules/account/mailer.h/.cc` | 配置本地调试目录时生成含验证码的 `.eml` 文件；未配置 SMTP 返回“邮件服务不可用”状态码 | `N-01` | ≤ 250 行 |
| `AUTH-09` | 密码登录 Service + HTTP `/api/v1/auth/login`（先限流后 Argon2、未知邮箱跑伪哈希、签发 token） | `service.cc` 增量、`src/modules/account/http.h/.cc`、单测 | 30 次/5 分钟 IP 限流生效；错误密码统一返回模糊错误；成功返回 token+过期时间；日志无明文密码 | `AUTH-06`、`AUTH-04`、`N-11` | ≤ 300 行 |
| `AUTH-10` | Token resume（旋转）与登出（吊销当前 token 并触发关闭会话）HTTP/会话服务接口 | `service.cc`/`token_store` 增量、测试 | resume 返回新 token 且旧 token 失效；登出后 token 再 login 状态无效（resume 拒绝） | `AUTH-05`、`AUTH-09` | ≤ 220 行 |
| `AUTH-11` | 修改密码/重置密码吊销全部 token（可选关闭在线连接）逻辑与接口 | `src/modules/account/passwd.*`、测试 | 改密成功后该账号所有旧 token 的 resume 均失败；旧密码不可登录新密码可登录 | `AUTH-09` | ≤ 250 行 |
| `AUTH-12` | WSS 会话首帧鉴权、单账号单活踢下线、心跳处理（DB 复查封禁/吊销状态） | `src/session/auth_handshake.h/.cc`、测试 | 匿名连接 10 秒内未认证被关闭；账号 B 登录使账号 A 旧连接收到 kick 并关闭；被吊销 token 心跳踢下线 | `AUTH-10`、`N-14`、`N-15` | ≤ 320 行 |
| `ROLE-01` | `role` 模块迁移 v1（`role`、`role_building` 表）+ `RoleRepository`（按 `(account_uuid, zone_id)` 唯一约束） | `src/modules/role/schema.*`、`repository.*`、单测 | 同区服重复建角返回明确冲突码；不同区服可各有一个角色；UUID 生成唯一 | `N-07` | ≤ 300 行 |
| `ROLE-02` | `zones` 配置加载（`zones.conf`）与 `ZoneService`（区服列表、开放状态、选服会话状态迁移） | `src/modules/role/zone_config.h/.cc`、`zone_service.h/.cc`、单测 | 未登录选服被拒；区服关闭时不能进入；选服成功记录当前 `zone_id` | `AUTH-12` | ≤ 250 行 |
| `ROLE-03` | 区服列表/选服/退出区服消息 codec（按真实线序手写字段，配 golden hex） | `src/modules/role/zone_codec.h/.cc`、测试 | 每个 codec 对真实字节向量 decode/encode 往返字节一致；尾随字节检查符合协议约定 | `N-05` | ≤ 260 行 |
| `ROLE-04` | 区服命令 handler 接入 router（未选服只允许区服类命令的门控状态机） | `src/modules/role/zone_handler.h/.cc`（+ manifest 1 行）、测试 | 未选服直接发游戏业务命令收到明确拒绝或忽略；选服后状态变为已选服 | `ROLE-02`、`ROLE-03`、`N-19` | ≤ 250 行 |
| `ROLE-05` | 角色创建规则与 `RoleRepository` 写入（名称非唯一但长度/字符校验、默认 3 建筑 level 1、初始角色事务） | `src/modules/role/role_service.h/.cc`（建角部分）+ 单测 | 名字为空/超长/含控制字符拒绝；建角同事务写入 role+3 建筑；已有角色再建返回冲突 | `ROLE-01` | ≤ 280 行 |
| `ROLE-06` | 角色详情/创建/恢复角色信息 codec（含 `u64` exp/gold、`u32` diamond、体力/徽章/exp_to_next 等） | `src/modules/role/role_codec.h/.cc`、测试 | golden hex 字段逐字节一致；大数值 `u64` 不溢出；exp 分母来自等级曲线表而非硬编码 | `ROLE-05`、`CFG-03` | ≤ 260 行 |
| `ROLE-07` | 角色创建/查询与主城建筑等级查询 handler（写库提交后发送角色帧与建筑信息帧） | `role_service.h/.cc`、`role_handler.h/.cc`、`home_codec.*`、manifest 1 行 | 断线重连拉取角色信息与创建后一致；某建筑无记录时按原协议省略/0 级口径返回而非伪造数据 | `ROLE-04`、`ROLE-05`、`ROLE-06`、`N-20` | ≤ 350 行 |
| `ROLE-08` | 主链路 Python 黑盒测试：启动临时服（临时 DB/随机端口）→ HTTP 注册/登录 → WSS 鉴权 → 选服/建角 → 心跳 → 重连恢复 | `server/tests/e2e/test_auth_role_flow.py` | 全流程断言通过；测试结束自动清理子进程和临时目录；连续运行 3 次稳定无端口冲突 | `ROLE-07` | 纯测试代码 |

---

### 阶段 P4：确定性战斗引擎与回放编码（纯 C++ 库）

> 对应需求：`FR-070`。`pkqgo_battle` 静态库 CMake 配置为不链接 `net` 和 `storage`（由 `P0-05` 脚本验证 include 边界）。

| ID | 任务目标与内容 | 改动白名单 | 验收标准 | 依赖 | 预算 |
|---|---|---|---|---|---|
| `BAT-01` | 定义战斗纯数据结构（`FighterSnapshot`、`SkillRef`、`BattleAction`、`BattleEvent`、`BattleInput`、`BattleResult`）与上限常量（最大回合、最大动作链） | `src/battle/types.h`、测试包含编译 | 纯头文件可被任何无 IO 环境包含；常量与文档一致 | `P0-03` | ≤ 150 行 |
| `BAT-02` | 可复现 PRNG 封装（显式 seed，禁止 `rand()`）与稳定出手顺序排序（速度降序、站位升序 tie-break） | `src/battle/rng.h/.cc`、`src/battle/initiative.h/.cc`、测试 | 同种子 1,000 次随机序列完全一致；相同速度 8 个单位多次运行顺序完全一致 | `BAT-01` | ≤ 180 行 |
| `BAT-03` | 基础整数基点伤害/治疗公式（攻防系数、暴击基点、浮动区间、减伤上限与保底伤害） | `src/battle/formula.h/.cc`、测试 | 所有系数为整数基点运算；极值（0 防/超高暴伤/减伤 99%）不溢出 int64、不出现负伤害崩溃 | `BAT-02` | ≤ 260 行 |
| `BAT-04` | 最小回合调度器（普攻循环 + 胜负判定 + 最大回合超时兜底，先不接复杂技能表） | `src/battle/engine.h/.cc`（首版）+ 测试 | 两场同配置同种子战斗逐事件完全一致；双方互奶不死时按上限回合停止并给出明确结果 | `BAT-03` | ≤ 300 行 |
| `BAT-05` | 技能配表行结构加载（`skill` / 相关效果表只读字段）与 `EffectType → EffectHandler` 函数指针注册表 | `src/battle/skill_table_view.h`、`effect_registry.h/.cc`、测试 | 启动注册查重；未知 effect type 在**战前校验**直接报错不进入半场失败 | `CFG-06`、`BAT-04` | ≤ 260 行 |
| `BAT-06` | 目标选择器（单体、前排、全体、血量最低、随机 N 个等按 M46 已验证口径枚举） | `src/battle/target_selector.h/.cc`、测试 | 死亡单位不被选中；候选不足 N 时按规则返回实际可用数；随机选择消耗固定次数 PRNG | `BAT-02` | ≤ 240 行 |
| `BAT-07` | Buff 实例模型与添加/叠加/刷新/驱散/按回合到期清理（先支持纯数值加成与免疫标记） | `src/battle/buff.h/.cc`、测试 | 同 Buff 叠加规则正确；回合末到期移除后属性回算正确；驱散只移除可驱散类型 | `BAT-03` | ≤ 320 行 |
| `BAT-08` | 触发时机管道（战前、回合开始、出手前、命中后、受击后、死亡时；带每链最大触发深度防反击死循环） | `src/battle/trigger_pipeline.h/.cc`、测试 | 构造 A 反击 B、B 反击 A 的配置也在深度上限处停止并记录截断标记 | `BAT-07` | ≤ 260 行 |
| `BAT-09` | 第一批效果族实现（直接伤害、持续伤害 DoT、治疗、护盾；各配独立 golden case） | `src/battle/effects/direct.*`、`tests/unit/battle_effects_basic_test.cc` | 每个效果族独立用例覆盖正常/免疫/护盾优先吸收/死亡目标跳过；加入引擎后回放一致 | `BAT-08` | ≤ 350 行 |
| `BAT-10` | 第二批效果族实现（眩晕/沉默等控制标记及出手跳过、驱散、净化） | `src/battle/effects/control.*`、测试 | 眩晕单位跳过行动且不消耗目标无效的额外触发；净化只清负面 Buff | `BAT-09` | ≤ 320 行 |
| `BAT-11` | 第三批效果族（被动/光环属性修正、复活/免死，按 M46 已审计批次逐项小步接入） | `src/battle/effects/passive_revive.*`、测试 | 每加一个效果类型附带一个固定种子战例；光环随携带者死亡移除 | `BAT-10` | ≤ 350 行 |
| `BAT-12` | `BattleEvent → structDatas` 编码器第一段：fighter 列表与基础普攻/伤害/胜负结构 | `src/battle/fight_codec.h/.cc`（首段）、golden hex 测试 | 编码字节与既有已验证服务端 `structDatas` 样本逐字段对齐；无尾随脏字节 | `BAT-04`、`N-04` | ≤ 320 行 |
| `BAT-13` | `structDatas` 编码器第二段：技能动作、Buff 动作、额外血条/护盾字段分支（按真实线序条件分支） | `src/battle/fight_codec.h/.cc`（增量）、golden 测试 | 所有条件分支都有独立 golden hex 覆盖；`PreRead` 分支解码回读测试一致 | `BAT-12`、`BAT-11` | ≤ 350 行 |
| `BAT-14` | Golden Replay 基准集固化：N 场典型阵容 + seed + 配表快照版本 → 结果哈希与事件摘要 JSON | `tests/fixtures/battle_golden.json`、生成脚本（`tools/tables/` 或 `scripts/`）与校验测试 | CI 运行引擎比对哈希；任何非预期战斗行为改变立刻报具体场次和首个分歧事件序号 | `BAT-13` | ≤ 150 行（不含 fixture 数据） |

---

### 阶段 P5：C++ 核心玩法模块（全部按五连 PR 落地）

> 对应需求：`FR-060`。  
> **通用白名单**：`src/modules/<m>/` 下对应文件 + 对应单测 + PR-E 的 `tests/e2e/test_<m>.py`；允许的唯一公共文件改动是 `src/modules/manifest.cc` 加 **1 行**注册。  
> **通用验收**：PR-A/B/C/D 各自带 GoogleTest 且全绿；PR-E 跑真实进程黑盒（含重启保留与关键写操作的 SIGKILL 保留）通过。下表为简洁起见不再每行重复这两句。  
> **通用预算**：下表“预算”指单个 PR 手写生产代码预算（测试另计）。若某 PR 预估超过 400 行，按 codec 消息族或 domain 子规则继续拆成 `a/b` 两个小 PR。

#### 5.1 背包与道具 `bag`（`FR-060`）

| ID | 子 PR 内容与范围 | 改动白名单（均在 `bag/` 与对应测试内，另加 manifest 1 行仅 D/E） | 本模块特有验收点 | 依赖 | 预算 |
|---|---|---|---|---|---|
| `BAG-01` | **Schema + Repo**：`item` 表（按类型拆行口径建模，如 Type-105 独立行）与 CRUD 仓储 | `bag/schema.*`、`bag/repository.*` | Type-105 多行不合并丢 UID；普通堆叠物数量更新原子生效；`foreign_keys` 启用 | `N-07`、`ROLE-01` | ≤ 320 行 |
| `BAG-02` | **Model**：背包容量/堆叠规则、数量增减、同类材料汇总选择的纯函数逻辑 | `bag/model.h/.cc` | 扣减不超过拥有数；分配多个材料行时顺序确定性（按 uid 升序）；不产生负数堆叠 | `BAG-01` | ≤ 280 行 |
| `BAG-03` | **Codec A**：背包列表/单物品查询与道具变更推送（含 `ItemProto` 已审计字段子集）的消息结构与 golden 测试 | `bag/codec.h/.cc` | 嵌套属性列表循环长度严格匹配真实字节；推送帧 cmd 与字段逐字节核对 | `BAG-01`、`N-05` | ≤ 350 行 |
| `BAG-04` | **Handler A**：背包查询、按 UID/类型获取与物品数量/增量推送的 Service+Router 接入 | `bag/service.*`、`bag/handler.*`、`bag/module.*`、manifest 1 行 | 推送包含最新权威数量；未选角请求被拒；feature flag 关闭时不注册 | `BAG-03`、`ROLE-07` | ≤ 320 行 |
| `BAG-05` | **Codec B + Model B + Handler B**：物品使用（只先做已审计且无嵌套冲突的 1～2 个 Type，复杂 Type 另立子任务）与出售 | `bag/use_model.*`、`bag/use_codec.*`、`bag/use_service.*`、测试 | 扣物品与发奖励同事务；背包满/材料不足拒绝且数量不变；Outbox 顺序为道具更新 → 货币/奖励推送 → 应答 | `BAG-04` | ≤ 400 行（超则 Codec 与 Handler 拆两 PR） |
| `BAG-06` | **Blackbox**：背包全流程黑盒 + 堆叠边界 + 重登保留 + 扣道具事务 SIGKILL 测试 | `tests/e2e/test_bag.py` | SIGKILL 后重启，道具扣减与奖励发放要么同时存在要么同时不存在，绝不出现扣了没发 | `BAG-05` | 纯测试 |

#### 5.2 装备 `equip`（`FR-060`，按装备子体系拆小批次，每批独立五连）

| ID | 子 PR 内容与范围 | 改动白名单 | 本模块特有验收点 | 依赖 | 预算 |
|---|---|---|---|---|---|
| `EQP-01` | 普通装备 Schema/Repo + 穿戴槽位归属 Model（含 `item_equip` 归属字段、槽位唯一性） | `equip/schema.*`、`equip/repository.*`、`equip/model.*` | 一件装备不能同时穿在两个精灵/槽位；换下装备正确回到背包且状态保留 | `BAG-05` | ≤ 360 行 |
| `EQP-02` | 普通装备查询/穿戴/卸下/强化（先 3 组核心协议）Codec + golden hex | `equip/codec.h/.cc` | 穿戴失败返回仅含状态码的短包格式与原协议一致（长度精确断言） | `EQP-01`、`N-04` | ≤ 350 行 |
| `EQP-03` | 普通装备穿戴/卸下/强化 Handler 与事务接入（强化等级/属性持久化、材料消耗） | `equip/service.*`、`equip/handler.*`、manifest 1 行 | 强化失败/金币不足无状态变更；穿戴后精灵战力/属性重算并触发对应推送 | `EQP-02`、`ROLE-07` | ≤ 380 行 |
| `EQP-04` | 普通装备 Blackbox（穿戴→强化→重登→卸下→再穿戴全链路与 SIGKILL 保留） | `tests/e2e/test_equip_basic.py` | 重启后装备等级、槽位、归属与强化属性一致 | `EQP-03` | 纯测试 |
| `EQP-05` | 装备升品/洗练属性确认等进阶子组（按已审计的 `ItemManager` / `PM_ZEquipManager` 子集拆成独立 Codec PR 与 Handler PR） | `equip/advance_*` 或按文件命名、测试 | 洗练临时属性未确认前不覆盖正式属性；确认与扣费同事务 | `EQP-04` | 每 PR ≤ 380 行 |
| `EQP-06` | 专属装备 / 神装（Alpha）/ 阵型装备（Formation）子模块：**每个子体系各自走五连 PR**（引用 `EQP-01` 模式复制任务卡），只纳入 §3.2 第 5 项列明的槽位/芯片/星级子集；已排除的 `cs_alphaGer_level_up 0x48b5` 等死入口不实现 | `modules/exclu_equip/`、`modules/alpha_equip/` 等各自独立目录（不塞进一个巨型 equip 文件） | 各子体系槽位区间（如特定 Type 槽位范围）校验独立测试；跨模块战力刷新通过领域事件触发 | `EQP-04` | 每 PR ≤ 380 行 |

#### 5.3 精灵养成 `ger`（`FR-060`）

| ID | 子 PR 内容与范围 | 改动白名单 | 本模块特有验收点 | 依赖 | 预算 |
|---|---|---|---|---|---|
| `GER-01` | 精灵 Schema/Repo（`ger` 核心字段与扩展列按迁移版本拆分，不在一个 v1 塞 100 列）与精灵查询/详情 Codec 与 Handler | `ger/schema.*`、`ger/repository.*`、`ger/info_codec.*`、`ger/handler.cc`（拆为 A/C/D 三个小 PR） | 批量精灵详情与增量更新 `0x28be` 等线序字段顺序一致；`u128` 战力字段无损 | `BAG-05`、`CFG-03` | 每 PR ≤ 360 行 |
| `GER-02` | 精灵升级（经验果）Model + Codec + Handler（可拆 3 PR：经验/跨级规则纯函数、升级包线序、扣果与等级经验写库） | `ger/level_*`、测试 | 跨级经验封顶/剩余经验按已审计 `getNewLevelByAddExp` 口径；背包经验果扣减同事务 | `GER-01`、`BAG-05` | 每 PR ≤ 350 行 |
| `GER-03` | 普通升星/进阶/批量进阶 Model 与材料选择校验（非主阵、非重复、品质/星级/闪光规则） | `ger/rank_model.h/.cc`、单测 | 非上阵、非幻影互斥、品质/星级/闪光等全部材料限制条件各有 1 个正反测试；不满足条件时不扣任何材料 | `GER-02` | ≤ 360 行 |
| `GER-04` | 普通升星/进阶 Codec 与 Handler（含扣金币/道具与精灵更新推送顺序） | `ger/rank_codec.*`、`ger/rank_service.*`、测试 | 成功按序推送货币/道具变更/精灵更新；材料从背包和精灵列表移除一致；重登保留 | `GER-03` | ≤ 360 行 |
| `GER-05` | 二次升星/转生/粉品分支/超星进化分支（每个独立分支线序各拆 Codec PR 与 Model+Handler PR，依据已审计升星/转生/分支进化线序） | `ger/transmigration_*`、`ger/branch_*` 等小文件 | 分支进化材料组阈值、不可变 star 上限、目标模板切换正确；排除清单中的 7 条魂装融合/洗练类命令**不建 handler** | `GER-04` | 每 PR ≤ 380 行 |
| `GER-06` | 精灵皮肤（列表/解锁使用/选择/切换默认）与 `0x28d1` 推送（含列表、选择、皮肤道具解锁推送） | `ger/skin_*`、测试 | 已拥有皮肤不可重复解锁扣道具；`skin_id=0` 回默认；重登皮肤保留 | `GER-01` | 每 PR ≤ 320 行 |
| `GER-07` | 阵型/队伍标签与图标快照（5 条队伍标签命令，注意 `0x28c4` 上传整份快照非简单参数、`0x28c2` 本地闭环价格口径记录） | `ger/tag_*`、测试 | 上传快照包含主 8 席+副官 128 席+道具/奖章条目+formationType，数组长度严格校验；`change_tag` 穿回装备一致 | `GER-01`、`EQP-04` | 每 PR ≤ 380 行 |
| `GER-08` | 觉醒与结晶（`cs_awake_*` 与 `cs_crystal_info/uplevel/uprank`）：拆 Codec PR 与 Model+Handler PR | `ger/awake_*`、`ger/crystal_*`、测试 | 结晶 11 槽前缀与等级经验公式按已审计口径；觉醒技能替换/取消幂等 | `GER-04`、`CFG-03` | 每 PR ≤ 360 行 |
| `GER-09` | 精灵合成/Mega/镜像转换（`cs_combine_*` 8 条）：拆 Model 规则 PR、Codec PR、Handler+黑盒 PR | `ger/combine_*`、测试 | 合成产物星级/资质与配表一致；镜像提交不复制已上阵原精灵 UID 冲突 | `GER-04` | 每 PR ≤ 360 行 |
| `GER-10` | 魂装只读属性聚合展示（仅既有查询属性，不实现合成/洗练操作）：属性汇总纯函数 + 路由排除测试 | `ger/soul_attr_view.*`、测试 | 路由注册表断言 `0x60e1`..`0x60ef` 7 个命令号均不存在 | `GER-01` | ≤ 200 行 |

#### 5.4 商店/扭蛋、邮件、任务/图鉴、副本、竞技与社交

| ID | 模块与子 PR 拆分方式 | 改动白名单 | 本模块特有验收点 | 依赖 | 预算 |
|---|---|---|---|---|---|
| `SHOP-01` | 商店 Schema/Repo（限购计数持久化）与商品列表/购买 Model（货币类型、单价、`getNowBuyLimit` 限购口径） | `modules/shop/repository.*`、`shop/model.*` | 限购跨重启不清零（除非按配置日重置口径实现，需写明）；余额不足不扣不发货 | `BAG-05` | 每 PR ≤ 300 行 |
| `SHOP-02` | 商店列表与购买 Codec（按具体 shop id/协议族拆 C1/C2） | `shop/codec*.h/.cc` | 商品数组与限购字段线序 golden 测试通过 | `SHOP-01` | ≤ 350 行 |
| `SHOP-03` | 商店购买 Handler（扣货币+发货+限购+任务事件同事务，Outbox 推送顺序固定）与 Blackbox | `shop/service.*`、`shop/handler.*`、`tests/e2e/test_shop.py` | SIGKILL 后限购次数与货币/商品增减严格一致 | `SHOP-02`、`N-20` | ≤ 380 行 |
| `GACHA-01` | 扭蛋池配置/权重校验与纯函数抽取器（可注入 seed 测试权重分布与保底/免费次数规则） | `modules/gacha/model.*` | 空池/权重总和 0 拒绝启动；给定 seed 抽取序列确定；免费抽次数按天/累计口径正确 | `CFG-04` | ≤ 280 行 |
| `GACHA-02` | 扭蛋信息/单抽/十连（免费抽与钻石抽）Codec 与 Handler（先支持已验证池 ID 子集） | `modules/gacha/codec.*`、`service.*`、`handler.*` | 背包/精灵满或超限处理与原口径一致；扣钻/发奖/新精灵入库同事务；结果列表数组正确 | `GACHA-01`、`GER-01` | Codec 与 Handler 分开 PR，各 ≤ 350 行 |
| `MAIL-01` | 邮件 Schema/Repo（邮件行、附件领取状态原子位/状态字段、角色邮件索引） | `modules/mail/schema.*`、`repository.*` | 同一邮件附件并发/重复领取只有一个事务成功翻转状态 | `N-07` | ≤ 300 行 |
| `MAIL-02` | 邮件列表/详情/领取/删除 Codec（字符串长度、附件列表、`more` 分页边界） | `modules/mail/codec.h/.cc` | 空附件、多附件、长正文中英文 UTF-8 长度按字节而非字符数编码 | `MAIL-01` | ≤ 320 行 |
| `MAIL-03` | 邮件 Handler 与后台发信接口（`SendMailToRole` 公开模块内接口）+ Blackbox | `mail/service.*`、`handler.*`、`tests/e2e/test_mail.py` | 一键领取只发成功项汇总奖励；领取入包与已领标记同事务；未读数正确 | `MAIL-02`、`BAG-04` | ≤ 380 行 |
| `TASK-01` | 领域事件总线（编译期类型化 topic、`SubscriptionGroup` 随模块禁用自动解绑）与任务 Schema/进度 Repo | `src/domain/event_bus.h`、`modules/task/schema.*`、`repository.*` | 模块禁用后总线不再向该模块投递事件；重复投递/乱序计数规则明确 | `N-17` | ≤ 320 行 |
| `TASK-02` | 任务条件计数器与领奖 Model（按任务类型 enum 映射计数事件，不用字符串匹配） | `modules/task/model.h/.cc` | 条件 ID（如伤害类 type 17/21、宠物养成类等）逐项对应真实来源；未实现来源只登记不伪造进度 | `TASK-01` | ≤ 350 行 |
| `TASK-03` | 主线/日常任务、成就、图鉴奖励：**各自拆 Codec PR 与 Handler+Blackbox PR**；图鉴激活/奖励判定严格按已审计配表 | `modules/task/`、`modules/pokedex/`（各自目录独立任务卡） | 未达标拒领、领取标记持久化、重复领取拒绝、领奖后战力/任务跳转条件正确 | `TASK-02`、`BAG-04` | 每 PR ≤ 360 行 |
| `DGN-01` | 副本 Schema/Repo（章节进度、星数 bitmask、剩余次数、扫荡/挑战记录）与关卡进度 Model | `modules/dungeon/schema.*`、`repository.*`、`progress_model.*` | 星数 bitmask 位运算准确；次数跨天重置口径明确且可注入时钟测试 | `N-07` | 每 PR ≤ 320 行 |
| `DGN-02` | 副本信息/章节详情/星级查询 Codec 与 Handler（不含战斗先通只读查询） | `modules/dungeon/query_codec.*`、`query_handler.*` | 已通关章节、可挑战章节锁定状态由服务端进度计算而非客户端猜 | `DGN-01`、`ROLE-07` | 每 PR ≤ 330 行 |
| `DGN-03` | 主线普通/精英挑战 Handler 接入 `pkqgo_battle`（扣体力/次数 → 跑纯战斗 → 掉落 → 写进度 → Outbox 结算与战报） | `dungeon/fight_service.*`、`fight_handler.*`、`fight_codec_adapter.*` | 挑战失败不推进关卡；体力/次数扣除与战斗奖励同事务；回放所需 `structDatas` 持久化 | `DGN-02`、`BAT-13` | 拆 Service PR 与 Handler/Codec PR，各 ≤ 380 行 |
| `DGN-04` | 扫荡、星箱/通关奖励领取、冒险 Boss 奖励已落地子集（各自独立 PR-E 黑盒） | `dungeon/sweep_*`、`dungeon/reward_*`、测试 | 扫荡券/次数限制、VIP 口径（如有）明确；Boss 奖励 bitmask 防重领；重登保留 | `DGN-03` | 每 PR ≤ 360 行 |
| `DGN-05` | 道馆核心（`PM_DojangManager` 4 条：信息/挑战/购买/收益领取）按五连 PR 接入；副本战报列表与回放存储读取接入 | `modules/dojang/`、`modules/dungeon/replay_*` | 道馆战斗/购买/收益与道馆徽章殿堂（不做）严格隔离；回放字段与当时战斗完全一致 | `DGN-03` | 每 PR ≤ 360 行 |
| `ARENA-01` | 异步竞技场/排行 Schema/Repo（名次表、挑战次数、战报列表）与异步匹配目标选择 Model（含机器人/快照兜底口径） | `modules/arena/schema.*`、`repository.*`、`model.*` | 挑战次数恢复与购买价格按已审计常量/配表；榜单排序分数降序+稳定次级键 | `BAG-05`、`GER-01` | 每 PR ≤ 330 行 |
| `ARENA-02` | 竞技场查询/刷新/挑战/领奖/战报回放按五连拆成 5～6 个小 PR（Codec 与 Handler 分开） | `modules/arena/` | 战斗接入 `pkqgo_battle` 且回放 `structDatas` 与当次一致；`winner/loser/rank` 胜者口径正确 | `ARENA-01`、`BAT-13` | 每 PR ≤ 350 行 |
| `SOC-01` | 世界聊天与喇叭查询（`cs_talk_world`、`cs_talk_recent_list`、`cs_trumpet_recent_list`）：拆 Codec PR 与 Handler PR | `modules/chat/codec.*`、`service.*`、`handler.*`、测试 | `familyTitle`/`roleTitle` 缺省按 `0xFF` 发送；消息长度与频率限制生效 | `AUTH-12` | 每 PR ≤ 300 行 |
| `SOC-02` | 好友列表/申请列表/互赠体力/好友探索（`cs_friend_*` 7 条）：拆 Schema/查询 PR、体力互赠 Model+Codec PR、Handler+黑盒 PR | `modules/friend/`、测试 | 每日赠送/领取上限校验；重登后剩余次数不重置；不实现多人好友房间聊天长尾 | `BAG-05` | 每 PR ≤ 330 行 |
| `SOC-03` | 排行榜查询（`cs_rate_class`、`cs_rate_info`、`cs_rate_search` 3 条）：Codec + Handler 两个 PR | `modules/rank/`、测试 | 榜单分页稳定无重复排名；搜索不存在名字返回空列表而非报错包错位 | `CFG-04` | 每 PR ≤ 280 行 |

#### 5.5 闭环准入验证任务（对应 PRD §3.3，先验证再决定是否开放玩法）

以下任务是**独立的准入测试交付物**：只新增测试脚本与结论报告，**不修改任何业务模块代码**（只允许在测试启动 fixture 中准备账号/等级/阵容数据）。每个任务单独提一个测试 PR（测试代码 ≤ 300 行 + 结论文档 ≤ 60 行），审查重点是测试确实走了正常协议流程，没有偷偷改库跳过状态机。

| ID | 验证任务与协议链 | 改动白名单 | 验收与判定标准（输出 PASS / FAIL） | 依赖 | 预算 |
|---|---|---|---|---|---|
| `ADMIT-01` | 卡洛斯玩法闭环验证（`cs_carlos_info` / 进入 / 移动 / 采矿 / 攻击 / 排行查询） | `server/tests/admission/test_admit_karos.py`、`docs/admission/karos.md` | 无需手工改库跳过战斗状态即可从正常入口进入并完成一次有效战斗或产出 → 重登积分与位置一致 → 判 PASS；若必须先依赖未实现的准备室房间推送 `0x520a` 或人工注入战场状态才能动 → 判 FAIL | `ROLE-08`、`BAG-06` | 0 行业务代码（测试 ≤ 300 行） |
| `ADMIT-02` | 巨龙遗迹闭环验证（`cs_carlos_relic_info` / 激活 / 挑战 / 奖励） | `server/tests/admission/test_admit_dragon.py`、`docs/admission/dragon.md` | 完整走进入→挑战→领奖→重登保持判 PASS；存在硬房间/状态阻断判 FAIL | `ROLE-08`、`BAG-06` | 0 行业务代码（测试 ≤ 300 行） |
| `ADMIT-03` | 公会基础与膜拜闭环验证（`cs_family_*` 创建/列表/退出/成员管理 + `cs_family_worship*`） | `server/tests/admission/test_admit_guild.py`、`docs/admission/guild.md` | 验证单人建会与成员/权限字段正确，膜拜与膜拜战斗扣次数发奖励重登保持；列出公会等级受限必须隐藏的功能按钮清单；全部达成判 PASS | `ROLE-08`、`DGN-03` | 0 行业务代码（测试 ≤ 300 行） |
| `ADMIT-04` | 双打联赛子集闭环验证（`cs_doublematch_*` 7 条与双打阵容 3 条） | `server/tests/admission/test_admit_double.py`、`docs/admission/double.md` | 验证不依赖未实现的 `0x520a` 匹配房间即可完成一场有效战斗与结算回放；若 `sign` 后无房间状态推进则判 FAIL | `ROLE-08`、`BAT-13` | 0 行业务代码（测试 ≤ 300 行） |
| `ADMIT-05` | 赏金玩法闭环验证（`cs_bounty_*` 5 条） | `server/tests/admission/test_admit_bounty.py`、`docs/admission/bounty.md` | 解锁/查询→挑战→领奖/购买次数→重启后次数与奖励位图一致判 PASS | `BAG-06`、`DGN-03` | 0 行业务代码（测试 ≤ 300 行） |
| `ADMIT-06` | 精灵特训闭环验证（`cs_special_training_*` 5 条） | `server/tests/admission/test_admit_special_training.py`、`docs/admission/special_training.md` | 学习/刷新/战斗/领回精灵后属性与消耗持久化一致判 PASS | `GER-02` | 0 行业务代码（测试 ≤ 300 行） |
| `ADMIT-07` | 事件挑战与 Buff 闭环验证（`cs_nanm_*` 4 条） | `server/tests/admission/test_admit_event_battle.py`、`docs/admission/nanm.md` | 开启→选 Buff→战斗→结算奖励→重登验证一致判 PASS | `DGN-03` | 0 行业务代码（测试 ≤ 300 行） |

**准入后的执行规则**：
- 某 `ADMIT` 任务结论为 **PASS**：在 `config/feature_scope.toml` 中开放该模块入口，并按五连模板为该玩法生成实现与面板子任务（每个 PR ≤ 400 行），同时补齐对应的客户端 E2E；
- 某 `ADMIT` 任务结论为 **FAIL**：将该玩法保留在 `config/feature_scope.toml` 的禁用与排除列表中，客户端不生成入口，服务端不为它新增 handler；若未来产品要求改造成“单账号机器人陪打”，必须另立产品变更单，不在本还原范围下偷跑。

#### 5.6 补充已落地的核心子系统任务（补齐五连拆分，与 §3.2 对齐）

| ID | 子 PR 内容与范围 | 改动白名单（均在对应模块目录与测试内） | 特有验收点 | 依赖 | 预算 |
|---|---|---|---|---|---|
| `LINEUP-01` | 核心阵容 Model + Repo：上阵/下阵/移动位置（`cs_ger_standup`、`cs_ger_unload`、`cs_ger_move_pos`）与槽位占用纯规则 | `modules/lineup/model.*`、`repository.*`、单测 | 与队伍标签快照分离建模；上阵精灵在幻影互斥位等占用冲突按规格拒绝；同槽位交换原子 | `GER-01` | ≤ 320 行 |
| `LINEUP-02` | 核心阵容查询/上下阵/调位 Codec（`cs_ger_pos_list` 等 9 条 `TK_TeamData` 命令）+ Golden Hex | `modules/lineup/codec.*`、测试 | `cs_ger_pos_list` 尾部与扩展字段按真实线序；各 cmd 的 `+1` 与非 `+1` 特例显式核对 | `LINEUP-01`、`N-05` | ≤ 360 行 |
| `LINEUP-03` | 核心阵容 Handler（同事务改阵容、重算战力、推送阵容与战力更新）+ Blackbox 重登测试 | `modules/lineup/service.*`、`handler.*`、manifest 1 行、`tests/e2e/test_lineup.py` | 上阵/下阵后退出重进阵容完全一致；战斗前阵容快照校验 | `LINEUP-02`、`ROLE-07` | 拆 Handler 与 Blackbox，各 ≤ 330 行 |
| `TRN-01` | 训练师天赋与形象卡（`cs_talent_*` 4 条、`cs_tvcard_*` 2 条）：拆 Schema/Model PR、Codec+Handler PR | `modules/trainer/talent_*`、`card_*`、测试 | 天赋撤销冷却/学习点数消耗按规格；形象卡选择校验已拥有状态 | `ROLE-05`、`CFG-04` | 每 PR ≤ 340 行 |
| `TRN-02` | 训练师专精/技能与特训（`cs_trainerprof_*` / `cs_trainerProf_*` 5 条、`cs_trSpecial_*` 3 条）：各拆 Model 与 Codec/Handler 小批 PR | `modules/trainer/prof_*`、`special_*`、测试 | 专精升级经验材料扣除原子；特训属性刷新有上下限 | `GER-02` | 每 PR ≤ 350 行 |
| `TRN-03` | 饲育产蛋/孵化/加速（`cs_trainerRear_*` 5 条）：拆 Schema/Repo PR、Model PR、Codec 与 Handler 各一个 PR | `modules/brood/`、测试 | 配方席位上限、孵化完成时间可注入时钟推进；加速扣钻与成熟发蛋同事务 | `GER-01`、`CFG-04` | 每 PR ≤ 350 行 |
| `TRN-04` | 宠物养成 `petRaise`（`cs_petRaise_*` 15 条）与平衡训练师（`cs_balancetrainer_*` 2 条）：各自建独立子目录，按 Model / Codec / Handler / Blackbox 拆 4 个以上小 PR | `modules/pet_raise/`、`modules/balance_trainer/` | 饱食度间隔、场地解锁进化次数阈值、随机属性范围均有单测；跨等级经验截断规则有正反用例 | `GER-01`、`BAG-05` | 每 PR ≤ 350 行 |
| `HOME-01` | 家园基础与种植驻守（`cs_home_info`、`cs_home_build`、`cs_homestead_*` 核心子集）：拆 Schema/Model、Codec、Handler 三个小 PR | `modules/homeland/`、测试 | 建筑升级消耗与等级上限按配表曲线；驻守精灵占用不与其他玩法冲突 | `BAG-05`、`LINEUP-03` | 每 PR ≤ 360 行 |
| `HOME-02` | 家园任务/灵气与家园兑换（`cs_home_bounty_task_info`、`cs_home_cirrus_*`、`cs_home_exchange`）：拆 Codec 与 Handler 两个 PR | `modules/homeland/task_*`、`exchange_*`、测试 | 任务完成次数与家园点奖励持久化；不可达的 `0x5145` 死按钮不注册独立假面板 | `HOME-01` | 每 PR ≤ 330 行 |
| `HOME-03` | 家园好友访问/日志/合成与家园 Boss（`cs_homestead_*` 剩余子集 + `cs_homeboss_*` 5 条）：拆 Model+Codec 与 Handler+黑盒 | `modules/homeland/`、`modules/home_boss/` | 好友操作次数限制；家园 Boss 血量/奖励状态重登保留 | `HOME-01` | 每 PR ≤ 350 行 |
| `MDL-01` | 奖章系统（`cs_medal_*` 11 条）：拆 Schema/Model 规则 PR、Codec PR、Handler+黑盒 PR | `modules/medal/`、测试 | 奖章激活/升级等边界行为严格对齐已审计状态码与成本（未开放项返回既定拒绝码而非崩溃）；进度累计持久化一致 | `BAG-05`、`TASK-01` | 每 PR ≤ 340 行 |
| `BOOK-01` | 精灵宝典与收集册（`cs_gerBook_*` 10 条、`cs_pkqBook_*` 2 条、`cs_gather_get_list`）：拆 Codec 与 Handler/查询 2～3 个小 PR | `modules/handbook/`、测试 | 任务/阅读奖励领取幂等；依赖跨服排行的奖励子项按关闭态处理，不发假奖 | `TASK-02` | 每 PR ≤ 340 行 |
| `SIGN-01` | 普通签到与新签到/月签（`cs_sign_reward*`、`cs_dSign_*` 9 条）：拆 Schema/Model PR、Codec PR、Handler+黑盒 PR | `modules/sign/`、测试 | 补签扣费与次数限制；每日/累计奖励重登防重领；跨天可注入时钟测试 | `BAG-05` | 每 PR ≤ 340 行 |
| `SIGN-02` | 七日成长奖励、活动列表/查询与体力活动（`cs_maintask_*`、`cs_activity_*` 等）：拆 Codec 与 Handler 两个 PR | `modules/activity/`、测试 | 未开启的充值类活动查询只回配置内安全状态，不开放充值占位购买 | `BAG-05` | 每 PR ≤ 330 行 |

---

## 5. 客户端离线资源与 CCB 转换管线任务（`FR-080`）

> 原则：Python 工具全部纯逻辑可单测；未知格式不静默跳过；生成资产与转换器代码分 PR。

| ID | 任务目标与内容 | 改动白名单 | 验收标准 | 依赖 | 预算 |
|---|---|---|---|---|---|
| `TOOL-01` | `.pvr.ccz` 解码器（`CCZ!` 16 字节头 + zlib + PVR v2 header mask 解码 RGBA4444 / RGBA8888，小端） | `tools/assets/decode_ccz.py` | 对 10 张已知颜色采样纹理解码后像素 hash 与预期一致；非 16/32 bpp 或头损坏明确报错 | `P0-03` | ≤ 180 行 Python |
| `TOOL-02` | `.plist` 图集解析与 Creator SpriteFrame 映射 JSON 输出（完整支持 rotated、offset、sourceSize） | `tools/assets/parse_plist.py` | 选 5 张含旋转/裁剪帧的图集，输出矩形+偏移+原始尺寸与原 plist 完全一致 | `TOOL-01` | ≤ 220 行 Python |
| `TOOL-03` | 纹理打包与共享去重：收集闭包引用的 PNG，按所属玩法归类并提取公共图集，生成 Creator 可用图集数据 | `tools/assets/pack_atlas.py` | 同一纹理不会同时打进两个不同玩法 Bundle；manifest 记录每个逻辑 key 归属唯一 Bundle | `TOOL-02` | ≤ 300 行 Python |
| `TOOL-04` | CCB v5 底层 Bit Reader（`readInt` 按位读取 + `alignBits` 字节对齐、byte/bool/float/UTF8/字符串缓存） | `tools/assets/ccbi/bit_reader.py` | 用合成位流测试跨字节非整字节读取后对齐位置精确；耗尽 buffer 抛带偏移异常 | — | ≤ 200 行 Python |
| `TOOL-05` | CCB v5 文件头（魔数 `0x63636269`、版本 5、`jsControlled` flag）与字符串缓存表解析 | `tools/assets/ccbi/header.py` | 正确解析样本头与字符串表；版本非 5 或魔数错误报明确异常 | `TOOL-04` | ≤ 150 行 Python |
| `TOOL-06` | CCB 节点树读取（嵌套 `CCBFile` 引用标记、节点类型名、属性 prop type 表骨架、成员变量名 `owner`/`member` 记录） | `tools/assets/ccbi/node_graph.py` | 读完整棵节点树后字节游标精确落在动画序列区起始位置（与已知偏移比对） | `TOOL-05` | ≤ 300 行 Python |
| `TOOL-07` | 基础显示属性解析 A：SpriteFrame、Position/Size/Anchor/Scale/Rotation/Skew、Color/Opacity、Visible、FlipX/Y、ZOrder | `tools/assets/ccbi/props_basic.py` | 对 20 个代表性 CCB 节点属性解析值与原 Cocos 显示结构抽样一致 | `TOOL-06` | ≤ 320 行 Python |
| `TOOL-08` | 控件属性解析 B：Scale9 insets/capInsets、LabelTTF/BMFont 字体与对齐、ProgressTimer 方向/百分比、MenuItem/ControlButton 状态贴图 | `tools/assets/ccbi/props_ui.py` | 九宫格边距非零样本、BMFont 样本、进度条方向样本全部解析正确 | `TOOL-07` | ≤ 320 行 Python |
| `TOOL-09` | 粒子、裁剪与自定义节点属性解析：ParticleSystem 内联参数/纹理引用、Clipping、Spine 自定义属性（`onHandlePropTypeSpineProperty` 对应格式）、子 CCB 引用路径 | `tools/assets/ccbi/props_custom.py` | Spine 节点解析出 skel/json 路径、skin、动画名、loop 标志；粒子发射参数齐全 | `TOOL-08` | ≤ 350 行 Python |
| `TOOL-10` | 未知 prop type / 节点类兜底策略：抛带 `file + byte_offset + prop_index` 的诊断错误，并输出未覆盖类型汇总表（用于排期补解析器） | `tools/assets/ccbi/errors.py`、解析器入口小改 | 人为构造未知 type 字节流立即报错且报告字节偏移；跑完闭包输出未覆盖清单 | `TOOL-09` | ≤ 150 行 Python |
| `TOOL-11` | CCB 时间轴解析 A：动画序列名、时长、loop、普通插值关键帧（位置/缩放/旋转/不透明度/可见性）与缓动类型 | `tools/assets/ccbi/timeline.py`（首段） | 时间轴轨道解析后与 CCB 动画时长一致；缓动枚举映射表完整有默认值告警 | `TOOL-09` | ≤ 320 行 Python |
| `TOOL-12` | CCB 时间轴解析 B：自定义关键帧与回调（Spine action/loop、粒子开关、SpriteFrame 切换、zorder、音效、回调 selector） | `tools/assets/ccbi/timeline_custom.py` | 关键帧 action 名与参数被无损写入 IR；未知回调类型报错不静默丢弃 | `TOOL-11` | ≤ 280 行 Python |
| `TOOL-13` | `ui.json` IR Schema 定义与 JSON Schema 校验器（节点树、memberRefs、callbackSelectors、timelines、assetRefs） | `tools/assets/ui_ir_schema.py` + JSON Schema 文件 | 所有通过转换器输出的样本 100% 过 schema；手动删掉 anchor 字段必校验失败 | `TOOL-12` | ≤ 250 行 Python |
| `TOOL-14` | 子 CCB 依赖解析与资源闭包展开（循环引用检测、按玩法归属 Bundle、生成引用清单） | `tools/assets/ccbi/dependency_graph.py` | 构造 A→B→A 循环依赖给出清晰报错；闭包包含所有间接 Spine/纹理/plist 依赖 | `TOOL-13` | ≤ 250 行 Python |
| `TOOL-15` | 生成 `asset-manifest.json`（逻辑 key、hash、大小、bundle、格式版本）与确定性打包脚本；生成资产独立输出目录 | `tools/assets/build_manifest.py` | 相同输入两次构建 manifest 字节级相同；增改一张图只改变对应 bundle hash | `TOOL-03`、`TOOL-14` | ≤ 260 行 Python |

---

## 6. 客户端内核与 UI 运行时任务（`FR-090`、`FR-100`、`FR-110`）

> 约定：`packages/wire`、`packages/protocol`、`packages/core` 禁止 import `cc`（由 `P0-05` 自动检查），每个 PR 都跑 `pnpm vitest` 和 `tsc --noEmit`。

| ID | 任务目标与内容 | 改动白名单 | 验收标准 | 依赖 | 预算 |
|---|---|---|---|---|---|
| `CC-01` | TS `ByteReader` / `ByteWriter`（DataView 大端、`u64` bigint 安全封装、`u128` 16 字节精度、`string` UTF-8、粘性错误 `ok`） | `client/packages/wire/src/reader-writer.ts` 与测试 | 与 C++ 共用同一份 `wire_vectors.json` 对拍通过；越界后粘性失败不抛裸 RangeError | `P0-06` | ≤ 260 行 TS |
| `CC-02` | TS 帧编解码（C→S `u16` 头 / S→C `u32` 头、`kind==0` 校验、流式 buffer 组帧）与 `ws` 消息封装约定 | `client/packages/wire/src/frame.ts` 与测试 | 半包/粘包测试与 C++ 同向量一致；非 0 kind 按约定拒绝 | `CC-01` | ≤ 220 行 TS |
| `CC-03` | 传输抽象 `SocketLike` 接口与浏览器 `WebSocket` 适配器（binaryType=`arraybuffer`） | `client/packages/core/src/socket-like.ts`、`browser-socket.ts` | 连接/消息/关闭/错误事件映射为统一回调；Node 测试中用 mock `SocketLike` 可驱动 | `CC-02` | ≤ 180 行 TS |
| `CC-04` | 微信小游戏 socket 适配器（`wx.connectSocket` 封装、ArrayBuffer 收发、平台生命周期断开识别） | `client/packages/core/src/wx-socket.ts` | 在 Node 中用注入的 fake `wx` 对象单测覆盖收发/主动 close/系统断网事件 | `CC-03` | ≤ 180 行 TS |
| `CC-05` | `NetClient` 会话与重连内核：状态机、心跳定时、指数退避+抖动、`connEpoch` 代次过滤、会话事件通知 | `client/packages/core/src/net-client.ts` 与测试 | fake clock 测试：断线 5 次后按退避间隔重连；旧 socket 迟到消息被 epoch 丢弃不触发回调 | `CC-03` | ≤ 300 行 TS |
| `CC-06` | Push-first 消息分发与 RPC pending 管理（显式 `replyCmd` 非强制 +1、同 cmd FIFO、超时与 `AbortSignal` 取消） | `client/packages/core/src/dispatcher.ts` 与测试 | 模拟“先收 3 个 push 再收非 +1 reply”顺序测试通过；面板取消后 reply 到达不再执行 then 回调 | `CC-05` | ≤ 260 行 TS |
| `CC-07` | `CoreStores` 框架（只读 selector 订阅、不可变状态替换通知、批量更新合并一帧通知）+ `RoleStore` | `client/packages/core/src/stores/store.ts`、`role-store.ts` | 订阅者在一次帧处理内只收到一次合并通知；外部无法直接修改 store 内部对象 | `CC-06` | ≤ 220 行 TS |
| `CC-08` | `BagStore` 与 `GerStore`（按道具/精灵增量推送与全量列表更新语义实现，处理删除行/覆盖行规则） | `client/packages/core/src/stores/bag-store.ts`、`ger-store.ts` 与测试 | 增量推送先扣货币后更新物品等任意到达顺序下最终数量与权威应答一致；按 UID 索引无重复 | `CC-07` | ≤ 260 行 TS |
| `CC-09` | 类型化事件总线（`EventMap` 泛型约束）与 `SubscriptionBag` 自动解绑、模块作用域 `EventBus` | `client/packages/core/src/event-bus.ts` 与测试 | `dispose()` 后所有通过该 `SubscriptionBag` 注册的回调 0 触发；类型错误编译期拦截 | `P0-06` | ≤ 140 行 TS |
| `CC-10` | `FeatureRegistry` 与 `FeatureContext` 窄接口装配、功能开关过滤、协议归属冲突启动检查 | `client/packages/core/src/feature-module.ts`、`feature-registry.ts` | 两个模块声明同一非多播 push cmd 时启动报错；未启用模块 `setup` 完全不被调用 | `CC-09` | ≤ 220 行 TS |
| `CC-11` | `NavigationRouter` 路由贡献表（`route -> handler`）、参数校验、功能锁检查与跳转历史 | `client/packages/core/src/router.ts` 与测试 | 跳到未注册/未启用路由返回明确错误；任务跳转携带参数能透传到目标 handler | `CC-10` | ≤ 180 行 TS |
| `CC-12` | `AssetScope` 资源引用计数与延迟 LRU 释放策略（纯逻辑管理器 + 资源释放回调接口，不直接耦合 `cc`） | `client/packages/core/src/asset-scope.ts` 与测试 | scope dispose 后资源计数 -1；TTL 到期才触发底层释放；TTL 内重新 acquire 取消释放 | `P0-06` | ≤ 200 行 TS |
| `CC-13` | `CcbViewFactory` 基础节点实例化（Node、Sprite、Label/BMFont、9-slice Sprite、位置/锚点/缩放/旋转/zorder） | `client/packages/ui-runtime/src/ccb-view-factory.ts`（放 Creator 适配层）与 Vitest mock 节点测试 | 节点层级与 memberRefs 路径全部可解析；Y 轴与 anchor 映射保持左下原点语义 | `TOOL-13`、`P0-06` | ≤ 320 行 TS |
| `CC-14` | 控件工厂增量：ProgressTimer（按原方向 clip/fill 或进度条等价实现）、ControlButton 三态、子 CCB 嵌套实例化与引用隔离 | `client/packages/ui-runtime/src/`（增量文件） | 子 CCB 的 memberRefs 归属子实例不污染父作用域；进度条 0%/50%/100% 表现正确 | `CC-13` | ≤ 260 行 TS |
| `CC-15` | `CcbTimelinePlayer` 核心插值与缓动（position/scale/rotation/opacity/visible、duration/loop/speed、`update(dt)`） | `client/packages/ui-runtime/src/timeline-player.ts` | 给定关键帧在 t=0/中点/结束时刻属性值精确；暂停/恢复/倍速行为符合预期 | `CC-13` | ≤ 300 行 TS |
| `CC-16` | `CcbTimelinePlayer` 自定义回调轨道（Spine 动作/循环、切帧、zorder、粒子开关、音效回调接口、完成事件） | `client/packages/ui-runtime/src/timeline-actions.ts` | 在指定时间点恰好触发一次回调；跳帧（大 dt）时不漏掉应触发的回调 | `CC-15` | ≤ 240 行 TS |
| `CC-17` | `SpineWidget` 封装 Creator Spine 3.8（加载 SkeletonData 共享缓存、`setAnimation`/`addAnimation`/`setSkin`/loop/完成事件） | `client/packages/ui-runtime/src/spine-widget.ts` | 同一 skel 实例化 5 次只触发一次资源加载；切 skin 与循环动画在 Creator 预览/Web 正常显示 | `CC-13` | ≤ 280 行 TS |
| `CC-18` | `SpineSlotBinder`（`lateUpdate` 同步骨骼世界坐标与旋转到子节点父空间）与 Spine 混合/裁剪属性配置封装 | `client/packages/ui-runtime/src/spine-slot-binder.ts` | Spine 骨骼移动时绑定其上的头像/血条节点坐标误差 < 0.5px；Spine 移除时节点状态清理 | `CC-17` | ≤ 180 行 TS |
| `CC-19` | `VirtualList` 虚拟列表组件（复用节点池、可视区计算、数据更新刷新、可变行高基础版） | `client/packages/ui-runtime/src/virtual-list.ts` | 1,000 条数据时实际实例化节点数 < 可视容量 2 倍；快速滚动后可见行内容不串位 | `CC-13` | ≤ 320 行 TS |
| `CC-20` | `UIManager` 窗口栈与分层（HUD/Window/Modal/Guide/Toast）、单例/多例面板、返回栈处理 | `client/packages/ui-runtime/src/ui-manager.ts` | 连续 open 两个 modal 后 close 回到第一个 modal；按 z 层排序不受打开先后顺序污染 | `CC-13` | ≤ 280 行 TS |
| `CC-21` | `UIManager` 异步打开防重与取消、窗口基类生命周期（`onLoadData/onBind/onClose`）与错误边界 | `client/packages/ui-runtime/src/ui-manager.ts` 增量、`window.ts` | 双击同一按钮只开一个面板；加载途中调用 close 后资源到达也不弹出面板；面板抛错被捕获关闭不影响主循环 | `CC-20` | ≤ 220 行 TS |
| `CC-22` | 竖屏设计分辨率与安全区/letterbox 适配器（Web 宽屏居中黑边/背景延展、刘海屏安全区偏移、Android 返回键入口） | `client/packages/ui-runtime/src/viewport-adapter.ts`、`client/apps/*/platform-entry.ts` | 在 16:9、19.5:9、4:3、iPhone 刘海尺寸模拟下，核心 CCB 坐标保持不变且无裁切遮挡 | `CC-20` | ≤ 180 行 TS |

---

## 7. 客户端玩法模块与垂直切片任务（`FR-060`、`FR-110`、`FR-120`）

> 客户端玩法目录统一为 `client/features/<feature>/{index.ts,net.ts,state.ts,model.ts,panels/}`。  
> **拆分铁律**：每个玩法按 `net.ts（协议+golden 向量）→ model.ts（纯逻辑 Vitest）→ 主面板 Controller 1 个 PR → 次级弹窗子面板独立 PR → 集成截图/E2E PR` 拆。`ui.json` 转换产物单独走资产 PR，绝不混在 TS 代码 PR 里。

### 7.1 客户端登录、主城与 M2 垂直切片（最高优先级）

| ID | 任务目标与内容 | 改动白名单 | 验收标准 | 依赖 | 预算 |
|---|---|---|---|---|---|
| `CF-01` | 登录模块 `auth`：`net.ts`（HTTPS 登录/resume 请求封装与响应 schema 校验）与 `model.ts`（邮箱密码表单校验规则） | `client/features/auth/net.ts`、`model.ts` 与测试 | mock fetch 单测通过；非法邮箱/短密码前端先拦截；错误码映射为友好提示文本 key | `CC-07` | ≤ 220 行 TS |
| `CF-02` | 登录面板 Controller（绑定转换后的 `gui_login_main` 根面板成员引用，仅登录框 + 登录按钮 + 错误提示；动效背景单独一个子组件 PR） | `client/features/auth/panels/login-panel.ts` 与 mock store 测试 | 点击登录触发 `net` 调用且 loading 防连点；失败显示错误且不闪退；测试可实例化 | `CF-01`、`CC-21` | ≤ 300 行 TS |
| `CF-03` | 登录背景场景 `CcbTimeline` + 粒子发射器渲染适配（`CCParticleSystem` 内联参数转 CPU/引擎发射器参数） | `client/packages/ui-runtime/src/particle-adapter.ts`、`client/features/auth/login-background.ts` | 与原版登录场景截图对比：云/水晶/星球/光柱相对位置一致，粒子正常发射不报错 | `CC-16`、`CF-02` | ≤ 350 行 TS |
| `CF-04` | 选服/建角模块 `role-entry`：协议 codec（显式大端 TS 函数）+ Golden hex 测试 | `client/features/role-entry/net.ts` 与测试 | 与 C++ `ROLE-03`/`ROLE-05` golden hex 文件双向对拍一致 | `CC-01`、`ROLE-03` | ≤ 260 行 TS |
| `CF-05` | 选服与建角面板 Controller（列表选择区服、输入名字、建角错误码展示） | `client/features/role-entry/panels/*.ts` 与测试 | 已有角色直接进主城流程分支；无角色显示命名界面；建角成功后写入会话角色信息 | `CF-04`、`CC-19` | 每面板 PR ≤ 300 行 |
| `CF-06` | 主城顶栏 `role-header`：绑定 `gui_role_header.ccbi` 成员引用（头像框、名字、等级位图数字、经验条裁剪、四货币框） | `client/features/home/panels/role-header.ts` 与测试 | 订阅 `RoleStore` 自动刷新；货币/等级数字位图拼接位置与 CCB 间距一致；exp 分母为 0 时不画满条 | `CC-07`、`ROLE-07` | ≤ 320 行 TS |
| `CF-07` | 主城功能按钮列 `home-buttons`：按 `gui_main_castle.ccbi` 原始左右列与 scale 摆放（先还原原版竖屏两列，不做横屏一排重排），含未开放入口按 `functions` 规则隐藏 | `client/features/home/panels/home-buttons.ts` 与测试 | 各图标位置/缩放与原 CCB 参数一致；点击通过 `NavigationRouter` 跳转，未知功能走明确提示 | `CF-06`、`CC-11` | ≤ 300 行 TS |
| `CF-08` | 主城场景与家园建筑（`obj_home_state1.ccbi` 原始坐标、建筑名称牌、等级数字簇与等级数据绑定） | `client/features/home/index.ts`、`panels/home-scene.ts` | 在 640×1222.5 参考系下各节点与 CCB 位置误差 < 0.5 设计像素；服务端等级变更后数字簇正确重绘 | `CF-07`、`ROLE-07` | ≤ 340 行 TS |
| `CF-09` | 战斗表现核心模型：`structDatas` 纯 TS 解码为 `BattleReport` 与 `TimelineClip[]`（先覆盖副本普通攻击/伤害/血量/胜负片段，含 golden hex） | `client/packages/battle-view/src/report.ts`、`compiler.ts` 与测试 | 用真实服务端副本战报字节解码后单位数、动作数、伤害值与胜负面完全一致 | `CC-01`、`ROLE-07`（联调） | ≤ 350 行 TS |
| `CF-10` | 战斗场景播放器 `BattleDirector`（播放/暂停/倍速/跳过的终态确定性推进，血条与伤害数字对象池） | `client/packages/battle-view/src/director.ts`、`damage-label-pool.ts` | 跳过时立即收敛到目标时间点的 HP/存活状态；连续播放与 3x 速播放最终状态一致 | `CC-17`、`CF-09` | ≤ 350 行 TS（超则 UI 特效部分另拆） |
| `CF-11` | 副本章节列表/关卡详情与战斗入口 `dungeon` 模块（`net.ts` codec + 主列表面板 + 关卡详情弹窗拆 3 个 PR） | `client/features/dungeon/net.ts`、`panels/*.ts` | 章节列表使用 `VirtualList`；关卡锁定/星数与服务器下发一致；点击挑战发正确 cmd | `CC-19`、`DGN-02` | 每 PR ≤ 320 行 TS |
| `CF-12` | 副本结算面板与星箱奖励面板 Controller（胜利/失败分支、掉落列表虚拟展示、再次挑战按钮状态） | `client/features/dungeon/panels/result-panel.ts` 等 | 结算字段与服务端结算帧一致；点确定关闭回副本场景并刷新角色货币与体力 | `CF-10`、`CF-11` | 每面板 PR ≤ 280 行 |
| `CF-13` | **M2 垂直切片三端联调与 Playwright E2E**：Web 端自动完成登录→建角→主城→打第 1 章副本→重登状态保持 | `client/apps/web/e2e/m2-flow.spec.ts`（纯测试） | 对真实启动的临时 C++ 服务端（非 mock）测试通过；生成主城与战斗关键帧截图供人工对照 arm64 截图 | `CF-08`、`CF-12`、`ROLE-08`、`DGN-04` | 纯测试 |

### 7.2 M3 核心玩法客户端模块（每个模块按“codec PR → model PR → 各面板独立 PR → 截图/E2E PR”展开）

| ID | 模块与面板拆分清单（每个子项都是独立 PR） | 改动白名单 | 特有验收点 | 依赖 | 单 PR 预算 |
|---|---|---|---|---|---|
| `CF-20` | **背包 `bag`**：① `net.ts` + golden 向量；② 背包主面板（`VirtualList` + 分类 tab + 容量显示）；③ 物品详情弹窗（使用/出售数量输入弹窗各自独立子组件 PR）；④ 出售/使用结果反馈与 Store 一致性 E2E | `client/features/bag/` | 使用物品后数量自动响应推送更新；出售确认弹窗防重复提交；截图与 arm64 背包面板区域对齐 | `BAG-06`、`CF-08` | 每个面板 ≤ 320 行 |
| `CF-21` | **精灵列表与详情 `ger`**：① `net.ts` + golden；② 精灵列表/筛选；③ 精灵详情主属性页（头像/Spine 立绘+五维属性+战力）；④ 升级页签（经验果选择与预览）；⑤ 升星材料选择页（材料校验预览逻辑放 `model.ts` 单测） | `client/features/ger/` | 升级/升星预览只做展示，结果以服务端推送为准；材料选择排除已选与上阵单位逻辑有 Vitest | `GER-01`、`GER-02`、`GER-04` | 每面板 ≤ 340 行；`net/model` ≤ 300 行 |
| `CF-22` | **精灵进阶与皮肤**：① 转生/进阶分支弹窗各自独立 Controller PR；② 皮肤列表与预览面板；③ 皮肤解锁/穿戴反馈与重登保持 E2E | `client/features/ger/panels/*`（新文件，不塞爆详情主文件） | 皮肤 Spine 预览切换正确；未解锁皮肤点击穿戴被禁用或正确提示 | `GER-05`、`GER-06`、`CF-21` | ≤ 300 行 |
| `CF-23` | **编队面板 `formation`**：① `net.ts` 整份快照 codec（含 8+128 席与尾部字段）+ golden；② 阵容槽位拖拽/点选交换（`model.ts` 纯位置交换逻辑先测）；③ 标签页切换与保存面板 | `client/features/formation/` | 上传快照字节长度与槽位数量严格对应；非法交换（超过主阵人数）在 model 层拦截 | `GER-07` | `net` ≤ 320 行；每面板 ≤ 350 行 |
| `CF-24` | **装备面板 `equip`**：① 普通装备列表与穿戴/强化面板；② 升品/洗练临时属性对比弹窗（“未确认属性”与“当前属性”并列渲染）；③ 专属/神装等子体系各建独立子目录或独立 feature 目录（按闭包体量决定，禁止一个 controller 超 600 行） | `client/features/equip/`（或独立子 feature 目录） | 洗练预览未点确认时关闭弹窗，界面属性回滚显示正式值；槽位红点与穿戴状态来自 Store | `EQP-04`、`EQP-05` | 每 PR ≤ 340 行 |
| `CF-25` | **商店与扭蛋 `shop` / `gacha`**：① 商店列表/限购标签/购买确认弹窗；② 扭蛋主面板（免费次数倒计时、单抽/十连按钮状态）；③ 抽卡结果展示面板（新精灵 Spine 展示、批量结果列表复用） | `client/features/shop/`、`client/features/gacha/` | 十连结果数量与数组严格一致；关闭结果页后再次打开不残留上次卡牌节点 | `SHOP-03`、`GACHA-02` | 每 PR ≤ 320 行 |
| `CF-26` | **邮件 `mail`**：① `net.ts`；② 邮件列表（未读标记/附件图标）；③ 邮件详情与附件领取；④ 一键领取结果弹窗 | `client/features/mail/` | 领取后按钮立即变已领取；附件数量显示来自服务端 item 表图标逻辑映射 | `MAIL-03` | 每 PR ≤ 280 行 |
| `CF-27` | **任务/日常/成就/图鉴**：① 任务面板与领取按钮状态（进度条比例来自服务端 `current/target`）；② 日常活跃度宝箱条；③ 成就与图鉴页签面板（每个独立 Controller PR） | `client/features/task/`、`client/features/pokedex/` | 任务点击“前往”调用 `NavigationRouter` 对应路由，不直接 `new` 其他模块面板类 | `TASK-03`、`CC-11` | 每 PR ≤ 300 行 |
| `CF-28` | **核心阵容面板（上下阵与调位，优先于标签快照）**：① `lineup/net.ts` 协议与 golden；② 阵容上下阵/调位面板（上阵、卸下、交换位置 `model.ts` 纯规则测试）；③ 与精灵详情“上阵”按钮联动 E2E | `client/features/lineup/` | 上下阵后角色战力与列表立即刷新；未选精灵时上阵按钮禁用；重登阵容一致 | `LINEUP-03`、`CF-21` | 每 PR ≤ 320 行 |
| `CF-29` | **签到与福利面板**：① 普通签到与新签到/累计奖励页（各自独立 Controller PR）；② 七日任务奖励面板；③ 活跃度/每日奖励面板 | `client/features/sign/`、`client/features/daily/` | 已领奖励按钮禁用且图标置灰；跨天重登状态正确 | `SIGN-01`、`SIGN-02` | 每 PR ≤ 300 行 |
| `CF-30` | **训练师养成面板**：① 天赋页；② 专精与技能页；③ 饲育产蛋/孵化槽位页；④ 宠物养成 `petRaise` 主面板（喂养/进化按钮分 Controller 拆小 PR） | `client/features/trainer/`、`client/features/brood/`、`client/features/pet-raise/` | 倒计时以服务端结束时间戳计算而非本地累加；材料不足时按钮禁用 | `TRN-01`、`TRN-02`、`TRN-03`、`TRN-04` | 每 PR ≤ 320 行 |
| `CF-31` | **家园系统面板**：① 家园建筑与主面板；② 种植驻守与合成弹窗；③ 家园任务与兑换弹窗；④ 家园 Boss 面板（各自独立 Controller PR） | `client/features/homeland/`、`client/features/home-boss/` | 各面板只读写所属 Store 切片；未实现家园子按钮（`0x5145`）不出现在界面上 | `HOME-01`、`HOME-02`、`HOME-03` | 每 PR ≤ 330 行 |
| `CF-32` | **奖章、宝典与排行榜面板**：① 奖章列表与详情弹窗；② 宝典任务/阅读页签（独立 Controller）；③ 排行榜主面板与分类切换（`VirtualList`） | `client/features/medal/`、`client/features/handbook/`、`client/features/rank/` | 排行分页滚动无重复行；奖章未满足条件显示差值文本 | `MDL-01`、`BOOK-01`、`SOC-03` | 每 PR ≤ 310 行 |
| `CF-33` | **好友与聊天面板**：① 好友列表/申请页签与互赠体力按钮；② 世界聊天窗口（历史列表 + 输入框长度限制） | `client/features/friend/`、`client/features/chat/` | 发送频率限制与冷却提示；不渲染不存在的称号字段 | `SOC-01`、`SOC-02` | 每 PR ≤ 300 行 |

---

> **准入通过玩法的客户端任务**：只有对应 `ADMIT-*` 任务结论为 PASS 的玩法，才允许为该玩法创建 `client/features/<mode>/` 实现任务（按“`net.ts` codec → `model.ts` 纯逻辑 → 主面板 → 子面板 → E2E”拆成 ≤ 350 行的独立 PR）。准入未通过的玩法一律不在主城内显示图标入口。

---

## 8. 三端发布、运维后台与验收收尾任务（`FR-120`、`FR-130`、`FR-140`）

| ID | 任务目标与内容 | 改动白名单 | 验收标准 | 依赖 | 预算 |
|---|---|---|---|---|---|
| `REL-01` | 生产反代配置（Caddy 或 Nginx 二选一，示例配置）：HTTPS/WSS 终结、静态 Web 托管、`/ws` Upgrade 头与长连接 read timeout 调大、管理端口不对外暴露 | `deploy/Caddyfile`（或 `nginx.conf`）与本地验证脚本 | 通过本机 HTTPS 反代访问 Web 与 WSS 全链路成功；直接访问管理端口外网地址失败 | `CF-13` | ≤ 100 行配置 |
| `REL-02` | Web 端切后台/回前台处理与音频首次交互解锁（暂停 CCB timeline/BGM、恢复时以服务端时间校准倒计时） | `client/packages/core/src/lifecycle.ts`、`ui-runtime` 增量文件 | 模拟后台 5 分钟回前台后倒计时直接跳到正确剩余秒数；未点击前无音频播放报错 | `CF-13` | ≤ 180 行 TS |
| `REL-03` | 客户端诊断环形缓冲（最近 100 帧 hex 摘要与耗时，登录凭证帧自动掩码）与错误一键导出按钮（设置面板内） | `client/packages/core/src/diag-buffer.ts`、测试 | 记录 200 帧只保留最新 100 帧；导出文本中不出现测试密码/token 原串 | `CC-06` | ≤ 200 行 TS |
| `REL-04` | 原生 APK 远程资源 Bundle 下载与本地缓存管理器（hash 校验、断点续传或失败重下、版本切换清理旧目录、可用磁盘检查） | `client/packages/core/src/remote-bundle.ts` 与测试（mock 文件系统接口） | 已下载且 hash 匹配时不重复下载；下载中断后重进能恢复或完整重下，损坏文件绝不加载 | `CC-12` | ≤ 350 行 TS |
| `REL-05` | 原生 Android 打包配置与最小权限检查（自有包名、arm64、INTERNET/ACCESS_NETWORK_STATE、debug/release 明文流量隔离）与真机冒烟脚本 | `client/apps/android/` 配置与说明 | `aapt dump permissions`（或等价工具）确认无多余权限；安装真机启动从远程地址拉取副本资源并跑完 M2 流程 | `CF-13`、`REL-04` | ≤ 150 行配置 |
| `REL-06` | Android 物理返回键接入 `UIManager` 与前后台会话自动 resume | `client/apps/android/` 平台桥接 TS、测试 | 打开弹窗按返回只关弹窗；主城连按返回弹退出确认；切后台再回来会话自动恢复 | `REL-05` | ≤ 160 行 TS |
| `REL-07` | 微信小游戏分包与远程 Bundle 配置：主包只留启动/登录/common，玩法代码放分包，贴图/Spine/配表放远程资源服务 | `client/apps/minigame/` 构建配置与分包映射清单 | 主包体积实测 ≤ 3.5MB 目标且不超微信硬上限；未下载分包玩法点击时按 `wx.loadSubpackage` 正确加载进入 | `CF-13`、`REL-04` | ≤ 200 行配置/TS |
| `REL-08` | 微信小游戏本地缓存上限与 LRU 文件清理（`wx.getFileSystemManager` 适配，超 300MB 先删最久未用非当前 Bundle 文件） | `client/packages/core/src/wx-cache.ts` 与注入 fake fs 测试 | 缓存超限后按访问时间淘汰最旧文件；当前使用中的 Bundle 文件绝不删除 | `REL-07` | ≤ 240 行 TS |
| `REL-09` | 管理后台 `/backup`（`VACUUM INTO`）与受保护 GM HTTP 接口（查角色、发邮件/道具），统一操作审计日志 | `server/src/admin/backup.h/.cc`、`gm.h/.cc` | 备份文件能在独立 SQLite 连接打开且数据完整；无管理 token 请求返回 401；每次 GM 操作审计日志字段齐全 | `N-23`、`MAIL-03` | 拆 backup PR 与 gm PR，各 ≤ 280 行 |
| `REL-10` | 无头 TS 客户端机器人（Node 直跑 `wire/protocol/core`，不依赖浏览器/Creator）执行完整新号核心闭环脚本 | `client/tools/bot/` 下独立 runner 脚本与集成测试 | 在临时目录起真实 C++ 服务端后，机器人自动完成登录→扭蛋→上阵→升级→副本 30001/30002→星箱→商店购买→装备强化→重登验证全流程并在 2 分钟内退出 0 | `CF-08`、`CF-12`、`ROLE-08`、`DGN-04` | ≤ 300 行 TS |
| `REL-11` | 性能与内存压测脚本：100 模拟 WS 会话持续 30 分钟混合请求（测 p95 延迟、RSS 内存曲线、慢连接队列）；客户端开关 50 面板循环 | `scripts/bench/` 压测脚本与报告模板 | 服务端 100 CCU 下 p95 达标、RSS 无持续增长泄漏趋势；客户端在目标真机上无 OOM 且纹理内存回落 | `REL-10` | ≤ 350 行脚本 |
| `REL-12` | ASan/UBSan/TSan 与 fuzz 全量门禁接入 CI 配置（Linux runner 跑纯 C++/TS/Python，Creator 构建跑自托管预装机器 runner） | `.github/workflows/` 或 CI 配置目录 | PR 触发纯逻辑全套测试 10 分钟内完成；ASan/TSan 报告为 0 | `N-21`、`P0-07` | 纯配置 |
| `REL-13` | 模块自研验收状态登记：对已通过自研客户端验收的模块，更新验收状态文档声明该模块以自研客户端作为独立验收端，不再依赖原客户端补丁环境 | `docs/modules/<m>_acceptance.md` | 每个模块附有自研客户端 E2E 断言与截图对比记录；仓库全局检查 0 个 Frida 脚本、0 个 `.so` 补丁文件 | 对应域客户端切片验收通过 | ≤ 50 行文档 |

---

## 9. 依赖总图与推荐执行节奏

### 9.1 里程碑依赖关系

```text
P0 工程与 CI 门禁（P0-01..P0-07）
  ├─→ C++ 基础与存储（N-01..N-07） ─→ 配表管线（CFG-01..CFG-08） ─┐
  └─→ 网络与会话底座（N-08..N-23） ────────────────────────────────┼─→ 账号与角色主城（AUTH-*、ROLE-*）
                                                                 │            ↓
  战斗纯库（BAT-01..BAT-14） ←── 配表 Row 加载 ────────────────────┘   背包 / 商店 / 精灵基础
          │                                                              │
          └────────────────────→ 副本挑战与回放（DGN-*） ←────────────────┘
                                     │
  CCB/资源转换器（TOOL-01..TOOL-15）──┼─→ 客户端内核（CC-01..CC-12）
                                     │            ↓
                                     └──────→ UI 运行时（CC-13..CC-22）
                                                  │
                                                  ↓
                              登录/主城/副本垂直切片（CF-01..CF-13）
                                                  │
                        ┌─────────────────────────┼─────────────────────────┐
                        ↓                         ↓                         ↓
                核心养成五连客户端          三端打包与远端资源包          无头机器人与压测
                （CF-20..CF-28）           （REL-01..REL-08）           （REL-09..REL-12）
                        └─────────────────────────┼─────────────────────────┘
                                                  ↓
                                      逐域登记自研验收完成（REL-13）
```

### 9.2 初期任务执行波次

初期任务按以下波次推进，每波内部任务改动白名单互不相交、可独立并行评审：

- **第 1 波（并行 2 个任务）**：`P0-03`（C++ 骨架与 CMake） + `P0-01`（闭包统计脚本）。
- **第 2 波（并行 2～3 个，白名单不相交）**：`P0-04`（行数门禁脚本） + `P0-05`（边界扫描脚本） + `N-01`（`Result<T>` 接口与实现）。
- **第 3 波（顺序推进协议基础，禁止并行改同一头文件）**：`N-02`（Reader 基础） → `N-03`（Reader 扩展） → `N-04`（Writer）。
- **第 4 波**：`N-05`（帧拆包） → `N-06`（SQLite RAII） → `N-07`（独立迁移器），同时另一条不交叉分支可跑 `CFG-01`（`.xb` 离线解密脚本）。

每波合入前运行一次完整基线脚本（`scripts/test_all.sh`）。

---

## 10. Reviewer 快速检查清单（每个 PR 对照打勾）

### 通用与规范（详见 `CODING_STANDARDS.md`）

- [ ] 本 PR 是否只改了任务卡白名单内的文件？生产代码是否 ≤ 400 行目标（未超 600 硬顶）？
- [ ] C++ 文件是否 `.h`/`.cc`、小写下划线命名、include guard（无 `#pragma once`）、2 空格缩进、80 列？`clang-format` 是否通过？
- [ ] 命名是否符合 Google 规范（PascalCase 类型/常规函数、`snake_case` 变量、`snake_case_` 成员、`kCamelCase` 常量、`enum class`）？代码和注释是否全英文？
- [ ] 是否无主动 `throw`（用 `Status`/`Result<T>`/`reader.ok()`）、无裸 `new/delete`、无 C 风格 cast、`override`/`explicit`/`nullptr` 正确使用？
- [ ] 函数是否短小（>40 行审视拆分、≤80 行硬上限）、嵌套 ≤ 4 层、单参数构造函数 `explicit`、虚基类虚析构？

### 边界与生命周期红线

- [ ] `string_view`/`span` 是否没有保存成跨生命周期的成员变量？数值窄化（如 `size_t` 转 `uint16_t`）是否先做了上界检查？
- [ ] Asio 异步回调是否没有 `[&]` 捕获，并正确通过 `weak_from_this()` / `self` 与 strand 管理生命周期？
- [ ] 网络来的 `count`/长度是否先对照剩余字节和硬上限校验再循环/分配内存？解析循环是否保证有界退出？
- [ ] 玩法写操作是否做到 **SQLite commit 成功后才发 Outbox 推送**？有没有整份 `Role` 深拷贝快照回滚？
- [ ] 是否出现跨模块私有 `#include`（C++）或跨 `features` 内部 `import`（TS）？纯逻辑包有没有偷偷 `import 'cc'`？
- [ ] 有没有新增空桩、假成功应答、注释掉的大段死代码或未登记在 `manifest` 的“野功能”？

### 测试与可回滚

- [ ] 是否证明开工前基线测试绿、改完后基线+新测试全绿（含 ASan/UBSan）？
- [ ] 协议编解码 PR 是否有真实 hex golden 对拍？写库模块是否有重启与 SIGKILL 断言？
- [ ] 该模块能否通过 feature flag 关闭而不影响主干启动和其他模块？这个 PR 能否独立 revert 而不弄坏后续不相关代码？
