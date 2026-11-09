# M12 —— 新手引导（`TK_TutorialManager`）

> 入口是 `HANDOFF.md`。本文件是引导模块的规格与验收表；状态变化写回
> `HANDOFF_NEXT.md` §1/§5，证据流水账追加到 `NEXT_STEP.md`。

## 1. 目标与判据

判据按 `HANDOFF.md` §1 的用户方向：**流程能走、不崩、不重复**。

| 切片 | 内容 | 判据 | 状态 |
|---|---|---|---|
| 12.1 | 引导状态持久化（`cs_role_get/log/set_guide_state`）| 跳过引导后冷启动，**不再**从第 1 步重放 | **已落地并真机验** |

## 2. 客户端证据（`libgame_fix28.so`，地址相对 `reverse/work/libgame_arm64.so`）

`TK_TutorialManager` 三个命令，请求体/回包都不带状态字节的包装：

| 命令 | 请求 | 回包 | 证据 |
|---|---|---|---|
| `cs_role_get_guide_state` | 0x27A9，空 | 0x27AA = **一个 `u16`** | `cs_role_get_guide_state @0x1e8566c`（`WriteBegin` → cmd → `WriteEnd`）；`sc_role_get_guide_state @0x1e89a38` 只做一次 `ReadUINT16`，成功就写进 `TK_TutorialManager+0x28` 再 `initData()` |
| `cs_role_log_guide_state` | 0x2798 = `u16` | **没有回包**（请求期望 cmd = 0） | `cs_role_log_guide_state @0x1e857fc` 只 `WriteUINT16(state)`；函数名是 log，客户端不等待 |
| `cs_role_set_guide_state` | 0x27AB = `u16` | 0x27AC = `u8 status`（只有 1 静默） | `cs_role_set_guide_state @0x1e8572c`；`sc_role_set_guide_state @0x1e858c8` 读一个 `u8`，非 1 打日志 |

字段语义（`TK_TutorialManager`）：`+0x1c curTypeID`、`+0x20 statusID`、
`+0x28` 是**服务端下发的引导状态**，`initData @0x1e89578` 用它决定从哪一步继续。
值本身是客户端自定的 opaque 标记：

- 真正玩过一步后客户端会 `0x27AB` 发 `36` 之类的阶段值；
- 点「跳过引导」时发 `0x2798 = 189`（`NEXT_STEP.md` 2026-11-08 那条也记过
  `statusID=189`）。

服务端**不解释**这些值，只存下来、登录时原样还回去。

## 3. 服务端模型（12.1 已实现）

- `role.guide_state`（schema v15，`INTEGER NOT NULL DEFAULT 0`）→ `Role::guide_state`。
- `World::OnRoleGetGuideState`：回 `u16 guide_state`。
- `World::OnRoleLogGuideState`：读 `u16`，变了就存（`SaveRole`），**不回包**
  （`ShouldAnswer` 里把 0x2798 静音，否则会多一帧 0x2799）。
- `World::OnRoleSetGuideState`：读 `u16`，改变就存，回 `u8 1`。
- 新角色是 0，所以**新号照常播引导**；只有客户端报告过的角色才会跳过。

## 4. 验收

| 位置 | 断言 |
|---|---|
| `tools/vertical_slice.py`（步骤 3c）| 新角色 `0x27A9 = 0` → `0x2798 = 189` → `0x27A9 = 189` → `0x27AB = 7` 回 status 1 → `0x27A9 = 7` |
| `tools/persistence_check.py`（阶段 14）| 记 189 → SIGKILL 重启仍是 189；`0x27AB = 42` 回 status 1 且 get 变 42；再重启仍是 42 |
| 真机（2026-11-09，12.1）| 冷启动 #1：主城弹「新的冒险开启了…」→ 点继续（`0x2798 = 1`）→ 跳过引导（`0x27AB = 36`、`0x2798 = 189`，库 `guide_state = 189`）→ 冷启动 #2：**直接进主城，没有再弹引导** |

## 5. 缺口

1. 引导**内容**（`tutorial.xml` 的阶段、奖励、强制点击）服务端没有建模，客户端
   自己跑；`tutorial.xml` id=2 指向的「冒险」按钮在本客户端是死节点
   （`HANDOFF_NEXT.md` §5.2.3），所以引导永远走不到第 3 步——这也是为什么
   跳过标记必须能持久化，否则每次冷启动都会被第 2 步卡住。
2. `0x27A9` 回的值是整型透传，没有做白名单；如果以后要按引导阶段发奖，
   得先把 `tutorial.xml` 的阶段表读进来。
