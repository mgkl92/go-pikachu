# pkq-server 架构设计（自建服务器取向）

目标：像 Minecraft 一样**单二进制启动、单节点可跑、数据可拷走**的自建服务器；
不是"滚服"运营形态，因此**拒绝**把原作的 Erlang 网关 + 多游戏节点 + Mnesia 集群照搬过来。

---

## 1. 定位与取舍

| 维度 | 原版（推断） | 本项目 |
|---|---|---|
| 部署形态 | 网关 + 多游戏节点 + 分服 | **单进程 / 单世界**，可多开 |
| 存储 | Mnesia（分布式内存库） | **SQLite（WAL）**，零运维 |
| 通信 | 跨节点 RPC | **进程内 Actor 消息**（可选 NATS） |
| 迭代方式 | 停服/热更 | **配置热重载 + 存档版本迁移** |
| 目标用户 | 运营团队 | **自建者**：一条命令跑起来，能改能备份 |

原则：**任何"能跑但不能自己维护"的组件都不引入。**

---

## 2. 进程与线程模型

```
┌──────────────────────────────────────────────────────────┐
│                        pkq-server (单二进制)              │
│                                                          │
│  IO 线程 x N (epoll/io_uring)                            │
│   ├─ 帧解码 → 命令队列（无锁 MPSC）                      │
│   └─ 响应队列 → 帧编码 → socket                          │
│                    │                                     │
│                    ▼                                     │
│  游戏逻辑线程 x 1（World Tick，20 TPS 固定步长）          │
│   ├─ 处理命令队列（每 tick 限额，防饿死）                 │
│   ├─ 世界推进：场景状态机 / 定时器轮 / AI                │
│   └─ 产出：响应消息、存档脏标记                           │
│                    │                                     │
│                    ▼                                     │
│  持久化线程 x 1（批量 upsert，SQLite WAL）                │
│  后台线程 x 1（备份 checkpoint、指标上报、GM 控制台）      │
└──────────────────────────────────────────────────────────┘
```

要点：
- **逻辑单线程** ⇒ 无锁、无数据竞争，等价于 Erlang "每进程单线程" 的收益，且性能更好
- IO 与逻辑之间只传**不可变消息**（POD + vector），不共享游戏对象
- 单 tick 预算 50 ms（20 TPS）；超预算时记录漂移告警并延迟，不丢逻辑

## 3. 逻辑分层

```
net/          帧编解码（已实现）、会话、心跳、限流、断线检测
protocol/     由 protocol.yaml 生成的 cs_/sc_ 编解码（1,295 条命令）
session/      登录、票据、重连（session token）、踢下线
world/        World：玩家容器、Scene 注册、tick 调度、定时器轮、随机种子
domain/       Player / Ger(精灵) / Item / Mail / Union / Battle（纯数据 + 不变式）
systems/      纯函数系统：背包、升级、强化、战斗结算、掉落、任务
tables/       配置表加载（.xb 解密 + TSV/XML 解析，已实现）
persistence/  Repository 接口 + SQLite 实现，脏标记批量落盘
admin/        GM 控制台（stdin/telnet 命令）、/metrics、日志
```

规则：
- `domain/` 不依赖 IO；`systems/` 只依赖 domain + tables
- 所有随机性来自 `Battle::seed`（可重放、可审计）
- 场景（迷宫/营地/PVP）用显式状态机，由 tick 驱动，不用回调地狱

## 4. 存储设计（SQLite）

```sql
account(id PK, name, pass_hash, created_at, last_login, banned)
role(id PK, account_id, level, exp, vip, gold, diamond, scene, x, y, version)
ger(id PK, role_id, type_id, star, exp, skills_json)
item(id PK, role_id, item_id, count, extra_json)
mail(id PK, role_id, title, body, attach_json, expire_at, read)
union_(id PK, name, notice, leader_role_id, tech_json)
battle_log(id PK, role_id, seed, result_blob, created_at)   -- 可复算审计
schema_meta(version)                                         -- 存档迁移
```

- 写路径：tick 末收集脏实体 → 持久化线程批量 `INSERT OR REPLACE`（单事务）
- 崩溃恢复：WAL + 每 60 s `wal_checkpoint`；启动时校验 `schema_meta.version`
- 备份：`VACUUM INTO` 热备成单文件，无需停服

## 5. 中间件选型（及"为什么不"）

| 需求 | 选型 | 说明 | 升级触发条件 |
|---|---|---|---|
| 存储 | **SQLite (WAL)** | 单文件、零运维、备份即拷文件 | 写 TPS > 2k 或需要多节点 → PostgreSQL |
| 缓存 | **进程内 hash + LRU** | 逻辑单线程，无需分布式缓存 | 多节点共享状态 → Redis |
| 消息总线 | **进程内 Actor 队列** | 无网络开销 | 跨服/多世界 → NATS（不选 Kafka） |
| 定时器 | **时间轮（tick 内）** | 与 Minecraft Tick 一致 | — |
| 日志 | **spdlog（异步）** | 结构化、可切文件轮转 | 集中采集 → Loki |
| 指标 | **/metrics (Prometheus 文本)** | 单进程足够 | — |
| 配置 | **TOML + 热重载** | 改完不重启 | — |
| 脚本/插件 | **Lua (sol2)**（可选阶段引入） | 活动/任务/GM 指令热更 | 需要沙箱隔离 → WASM |
| 网络 | **standalone Asio** 或自写 epoll | 避免 Boost 全量依赖 | 连接数 > 5k → io_uring |
| 序列化 | **自有二进制（不引 protobuf）** | 协议已固定，改动即破坏兼容 | 内部事件 → flatbuffers |

明确**不引入**：Kafka / ZooKeeper / Kubernetes / 服务网格 / 分布式事务。
它们把"自建"变成"运维项目"，与 Minecraft 式体验直接冲突。

### 可借鉴的成熟实现

| 参考 | 借鉴点 |
|---|---|
| Minecraft Java Server | 固定 tick、主线程持有世界状态、插件 API 边界 |
| Veloren（Rust） | 单二进制 + ECS + 数据驱动配置的工程化组织 |
| AzerothCore / TrinityCore | world tick + 关系库 + 表驱动内容，久经验证的分层 |
| Erlang/OTP | "每实体单进程 + supervisor 隔离故障"的思想（用 Actor 落地，不引入 BEAM） |
| skynet（Lua） | 服务 actor 化 + 消息驱动的横向扩展路径 |

## 6. 扩展路径（渐进，不预做）

```
M0  单进程单世界（目标形态）      ← 先做这个
M1  单进程多世界（世界分片到线程，存档仍在一个 SQLite）
M2  多进程：网关 + 世界进程（NATS 通信，会话票据路由）
M3  存档切 PostgreSQL（多节点共享）
```

## 7. 与已还原资产的对接

| 资产 | 位置 | 用法 |
|---|---|---|
| 帧格式 | `src/frame.cpp` | 已实现并与客户端约定一致 |
| 协议契约 | `protocol.yaml`（1,354 cs_ / 1,771 sc_，1,295 条含命令号） | 生成 codec + handler 桩 |
| 数据表 | `decoded_xb/`（1,033 表） | 启动加载为只读表对象 |
| .xb 解密 | `DecodeXb()` | 直接读原始 APK 资源 |

## 8. 待确认的三个决策

1. **世界模型**：一个世界一进程（Minecraft 式，最简单）还是单进程多世界？
2. **目标规模**：同时在线 100 / 1,000 / 10,000？（决定 SQLite 是否够、Actor 是否分片）
3. **扩展点**：是否需要 Lua 插件（决定是否引入脚本运行时与沙箱）

---

## 9. 决策记录（ADR，2026-10-24）

| 编号 | 决策 | 结论 | 影响 |
|---|---|---|---|
| ADR-01 | 世界模型 | **单进程单世界** | 最简部署；多世界能力预留（Scene 注册表已按可多实例设计），但不实现 |
| ADR-02 | 目标规模 | **100 CCU（同服）** | SQLite 足够；单 tick 线程足够；无需 Actor 分片 |
| ADR-03 | 网页端 | **需要**，形态待定（可玩 vs 可管） | 增加 `web/` 网关模块：WS + 同一帧格式；静态资源服务 |
| ADR-04 | Lua 脚本 | **M0 不引入** | 先用数据表 + C++ 插件接口；确有热更需求再评估 |

### 9.1 容量测算（100 CCU）

| 指标 | 估算 | 结论 |
|---|---|---|
| 在线连接 | 100 TCP + 少量 WS | 单 IO 线程即可，预留 4 |
| 命令速率 | 每人 ~2 条/s（操作密集时 5） → 200–500 msg/s | 单 tick 线程可轻松处理（50 ms 预算） |
| 内存 | 100 × 玩家档 ~200 KB + 表快照 ~300 MB | < 1 GB |
| DB 写 | 100 × 每 10 s 一次 upsert → ~10 写/s | SQLite WAL 余量极大 |
| 备份 | `VACUUM INTO` 秒级 | 可在线热备 |

### 9.2 网页端两条路线

**路线 A：可玩网页客户端（工作量大）**
- 需要：TS/JS 实现协议编解码（复用 `protocol.yaml` 生成）、资源转换（`.ccz`/`.ccbi`/`.plist` → 浏览器可用的图集/骨骼）、战斗表现层
- 服务端只需加：`web/` 模块（WebSocket 承载同一帧格式，或 JSON 包装）+ 静态站点
- 适合：想脱离 APK 玩、或做二次创作

**路线 B：可管理网页端（工作量小，建议先做）**
- 内容：账号/角色查询、GM 指令、存档备份下载、日志与指标、表数据浏览
- 服务端：HTTP + 简单管理 API（Bearer token），与游戏端口隔离
- 适合：自建者日常运维，1 周内可完成

两条路线共用 `web/` 模块骨架，先 B 后 A 不返工。

### 9.3 为什么 M0 不引入 Lua

Lua 的作用是"**不改二进制就能改行为**"，例如：
- 运营活动（限时双倍、节日任务）
- GM 指令的复杂逻辑
- 副本事件的脚本编排

代价：引入脚本运行时、沙箱边界、调试链路、错误隔离。

对 100 CCU 的自建服：
- 数值改动 → **数据表热重载**已足够覆盖 90% 需求（改表即生效）
- 行为改动 → C++ 插件接口 + 动态库热加载（`dlopen`）已够

结论：M0/M1 用"表驱动 + C++ 接口"，等确实出现"每周都要改逻辑但不能重启"的场景再引入 Lua。
