# MVP：极小可行服务器

> 目标：**一条命令启动，一个测试脚本跑通「登录 → 建角色 → 看精灵 → 打一场 PVE → 结算 → 存档 → 重启恢复」，战斗可重放。**
> 除这条链路外的一切，延后。

---

## 1. 现状盘点

### 已有（可直接复用）

| 资产 | 位置 | 状态 |
|---|---|---|
| 帧编解码 `[u16 len][u8 flag][u16 cmd][payload]`，应答 = cmd+1 | `src/frame.cpp` | ✅ 已验证 |
| SerBuffer（大端、长度前缀字符串、WriteBegin/End） | `src/ser_buffer.cpp` | ✅ 已验证 |
| 命令分发表 | `include/pkq/dispatcher.hpp` | ✅ 骨架 |
| .xb 解密 + TSV/XML 表加载 | `src/tables.cpp` | ✅ 已验证（platform_config 110 行） |
| TCP 服务端（每连接线程、自检） | `src/main.cpp` | ✅ 跑通 |
| 命令契约 1,294 条（含命令号） | `protocol.yaml` | ✅ 机器导出 |
| 数据表 1,033 张（已解密） | `~/pi-cwd/20261023/pkq/reverse/work/decoded_xb/` | ✅ |
| 经济设计（有限资源 + 保底） | `ECONOMY.md`、`UPGRADE_COST.md` | ✅ 已定结构 |

### 缺（MVP 必须补）

| 缺口 | 说明 |
|---|---|
| 会话与账号 | 登录、token、断线重连 |
| domain：Role / Ger | 角色与精灵的数据模型 + 不变式 |
| 战斗引擎 | 回合制、种子 RNG、服务端结算、可重放 |
| SQLite 仓储 | 持久化 + 崩溃恢复 |
| tick loop | 20 TPS、命令队列、脏实体收集 |
| 12 条命令 handler | 见下方清单 |
| 验收脚本 | 自动化跑通垂直切片 |

---

## 2. 范围

### 做（M0 垂直切片）

**12 条命令（真实命令号，来自 protocol.yaml）**

| cmd | 名称 | 归属 | 用途 |
|---|---|---|---|
| `0x300d` | `cs_version` | TK_LayerFirstLogin | 版本协商 |
| `0x2711` | `cs_account_login` | TK_LayerFirstLogin | 登录（账号/游客） |
| `0x2775` | `cs_role_info` | TK_RoleData | 角色信息（等级/货币/体力） |
| `0x28a1` | `cs_ger_info` | TK_GerManager | 精灵列表 |
| `0x28b0` | `cs_ger_detail` | TK_GerManager | 精灵详情（单只） |
| `0x27d9` | `cs_battle_progress` | PM_AbsolvedInterface | 关卡进度 |
| `0x27db` | `cs_battle_info` | PM_AbsolvedInterface | 关卡信息 |
| `0x27de` | `cs_battle_challenge` | PM_AbsolvedInterface | **发起战斗** |
| `0x27eb` | `cs_battle_reset_dungeon` | PM_ChapterInterface | 重置副本（日常） |
| `0x2969` | `cs_item_bag` | ItemManager | 背包列表 |
| `0x2979` | `cs_item_use` | ItemManager | 使用道具（经验丹等） |
| — | `cs_heartbeat`（自定义） | — | 心跳/保活 |

> 每条命令的响应 = 请求命令号 + 1，字段结构在实现时用 Ghidra 反编译对应 `sc_*` 解析函数确认。

**8 张数据表（子集）**

| 表 | 用途 |
|---|---|
| `xml/general` | 精灵属性（2,387 只，gerAttack/gerHpMax/SpeedGrow） |
| `xml/general_exp` | 等级经验曲线（**重定为 `16·L^1.85`，上限按星级**） |
| `xml/chapter/chapterlist` | 关卡列表 |
| `xml/chapter/chapterreward` | 关卡奖励（660 条） |
| `xml/skill/skill` | 技能表（1,485 条） |
| `xml/role_create` | 初始角色配置 |
| `xml/commonconfig` | 全局参数（体力上限、恢复速率等） |
| `xml/description/currency` | 货币类型 |

**4 张数据库表**

```sql
account(id PK, name, pass_hash, created_at, last_login, token, banned)
role(id PK, account_id, name, level, exp, gold, diamond, energy, scene, version)
ger(id PK, role_id, type_id, star, level, exp, skill1, skill2, skill3)
battle_log(id PK, role_id, stage_id, seed, result_json, created_at)
```

**战斗引擎（核心）**
- 回制，双方各有精灵队（1–6 只）
- **种子 RNG**：`battle_seed` 决定全部随机（暴击/闪避/掉落），可重放
- 服务端结算：只上报「意图」（挑战某关），服务端算结果
- 输出：`sc_fight_*` 结构（战斗录像 + 奖励）

**tick loop**
- 20 TPS 固定步长，命令队列限额（每 tick 最多 N 条）
- 体力恢复、定时器轮（重置副本、心跳超时）

### 明确不做（M1+，见第 5 节）

网页客户端、宠物子系统、升星/转生/神格、公会、邮件、聊天、商店、充值（含形式充值）、Lua、多世界、分布式、全量 1,294 命令、表热重载、GM 后台。

---

## 3. 工作项（按依赖顺序）

| # | 工作项 | 产出 | 验证方式 | 依赖 |
|---|---|---|---|---|
| 1 | **表加载扩展**：把 `decoded_xb/` 接入 `tables.cpp`，按需加载 8 张表，暴露查询接口 | `src/table_store.cpp` | 单测：加载 general 成功，查 2387 条 | — |
| 2 | **会话与账号**：token 生成、登录校验、游客建号 | `src/session.cpp` | 测试客户端能登录并拿到 token | — |
| 3 | **domain**：`Role` / `Ger` 数据模型（纯数据 + 不变式） | `include/pkq/domain.hpp` | 单测：创建角色、添加精灵 | 1 |
| 4 | **persistence**：SQLite 仓储，脏标记批量落盘 | `src/repository.cpp` | 单测：写入 → 重启 → 读回一致 | 3 |
| 5 | **战斗引擎**：回合制、种子 RNG、结算 | `src/battle.cpp` | 单测：同 seed 两次结果一致；不同 seed 结果不同 | 1, 3 |
| 6 | **命令 handler × 12**：解码请求、调 domain/battle、编码响应 | `src/handlers.cpp`（扩展） | 集成：每条命令往返成功 | 2–5 |
| 7 | **tick loop**：20 TPS、命令队列、体力恢复 | `src/world.cpp` | 集成：连续发 100 条命令不丢包 | 6 |
| 8 | **验收脚本**：模拟完整垂直切片 | `tools/vertical_slice.py` | **一条命令跑通并断言** | 1–7 |
| 9 | **GM 命令**（可选）：给资源、重置副本 | `src/gm.cpp` | 手动验证 | 6 |

---

## 4. 验收标准（可自动化）

```bash
cmake -S . -B build && cmake --build build -j
./build/pkq-server --port 12380 &
python3 tools/vertical_slice.py 12380
```

脚本必须断言：

1. ✅ `cs_version` 返回版本号，协议版本匹配
2. ✅ `cs_account_login` 成功，返回 token + 角色 ID
3. ✅ `cs_role_info` 返回等级 1、货币 0、体力 120
4. ✅ `cs_ger_info` 返回初始精灵（≥1 只，星级 2–3）
5. ✅ `cs_ger_detail` 返回单只精灵完整属性
6. ✅ `cs_battle_progress` 返回关卡 1 未通关
7. ✅ `cs_battle_challenge` 发起战斗 → 返回战斗结果（含 seed、胜负、经验/金币）
8. ✅ `cs_battle_progress` 更新为「关卡 1 已通关」
9. ✅ `cs_item_bag` 返回经验丹 ×N
10. ✅ `cs_item_use` 使用经验丹 → 精灵经验增加
11. ✅ **重启服务端** → `cs_role_info` / `cs_ger_info` / `cs_battle_progress` 数据恢复
12. ✅ **同 seed 重放战斗** → 结果完全一致

---

## 5. 估时（专注开发，不含联调返工）

| 阶段 | 工作项 | 估时 |
|---|---|---|
| 地基 | 1–4（表/会话/domain/persistence） | 2–3 天 |
| 核心 | 5–7（战斗/命令/tick） | 2–3 天 |
| 验收 | 8–9 | 1 天 |
| **合计** | | **5–7 天** |

> 说明：每条命令 handler 实现时需用 Ghidra 反编译对应 `sc_*` 解析函数确认字段，单条约 0.5–1 小时。12 条 ≈ 1 天。
> 战斗引擎的字段结构（`TK_NetStructFight::sc_fight_*`）需反编译确认，这是唯一「不确定估时」的点。

---

## 6. 优化阶段（MVP 之后，按优先级）

| 优先级 | 项目 | 依赖 | 估时 | 说明 |
|---|---|---|---|---|
| **P0** | 命令批量生成（1,294 条） | MVP | 1 天 | `gen_stubs.py` 已有，跑一次生成骨架 |
| **P0** | 表热重载 | MVP | 0.5 天 | 改表即生效，自建服刚需 |
| **P1** | 管理网页（能管） | MVP | 1 周 | 账号/角色/GM/备份/日志 |
| **P1** | 升星/转生/神格系统 | P0 | 2 天 | 数据已在 `ger_rank*`、`superger_rank` |
| **P2** | 网页客户端（能玩） | P1 | 2–4 周 | 资产转换 + TS 协议 + PixiJS |
| **P2** | 宠物子系统 | P0 | 1 天 | 表已在 `pet/pet_ger_*` |
| **P3** | 形式充值 + 经济系统 | P1 | 1 天 | `ECONOMY.md` 已定，落代码 |
| **P3** | 公会/邮件/聊天 | P0 | 3 天 | 社交链路 |
| **P4** | 性能：io_uring、Actor 分片 | — | 按需 | 100 CCU 不需要 |
| **P4** | Lua/插件 | — | 按需 | M0/M1 不引入 |
| **P4** | 多世界 / 分布式 | — | 按需 | M0 单世界 |

---

## 7. 关键设计决策（已定，不重复讨论）

| 决策 | 结论 | 出处 |
|---|---|---|
| 世界模型 | 单进程单世界 | ADR-01 |
| 目标规模 | 100 CCU | ADR-02 |
| 网页端 | 先「能管」后「能玩」 | ADR-03 |
| Lua | M0/M1 不引入 | ADR-04 |
| VIP | 保留，但只给便利不给上限 | ECONOMY.md §10 |
| 资源 | 日上限封顶 + 碎片定向兑换保底 | ECONOMY.md §10 |
| 战斗 | 服务端权威 + 种子 RNG 可重放 | 本文档 §2 |
| 协议 | 不引 protobuf，用自有二进制 | ARCHITECTURE.md §5 |

---

## 8. 待确认（阻塞 MVP 开工）

1. **初始精灵（已确认）**：御三家 + 皮卡丘，全部 5★，对应 `general` 表
   - `5020` 妙蛙种子（攻263/血986/速0.28）→ 妙蛙草 → 妙蛙花
   - `5100` 杰尼龟（攻184/血2811/速0.25）→ 卡咪龟 → 水箭龟
   - `5120` 小火龙（攻233/血902/速0.27）→ 火恐龙 → 喷火龙
   - `5130` 皮卡丘（攻282/血656/速0.27）→ 雷丘 → 雷丘王
   - `role_create` 只管性别，初始精灵由服务端在建角色时发放（选 1 只）
2. **关卡 1 的敌人配置？** 从 `chapter/chapterlist` + `chapterreward` 取，需反编译确认战斗发起的字段
3. **等级上限？** MVP 建议 50 级（曲线 `16·L^1.85`，1→50 ≈ 67 万经验，与日上限 160k 匹配 4 天满级，适合测试）
