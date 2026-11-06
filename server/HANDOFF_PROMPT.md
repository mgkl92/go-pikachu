# 交接提示词（开新会话时整段复制）

> 这份是给下一个人（或下一个会话）的“开机词”。与 `HANDOFF_NEXT.md` §2 冲突时以
> §2 为准；状态与下一步只看 §1/§5/§8。

---

接手 `pkq-server`：《去吧皮卡丘 / 热血精灵王》的 C++20 单机服务端（协议 framing、
SQLite 持久化、真机联调）。**M6 已完成，现在做 M7（持久化）**。

## 先读（按顺序；大文件禁止整读）

1. `server/HANDOFF_NEXT.md` —— 唯一上手摘要（约 20 KB）：§1 现状、§5 下一步、
   §8 环境与坑。
2. `server/M7_PERSISTENCE.md` —— M7 规格：目标、P0–P2 差距（带判据）、8 条验收矩阵。
3. 需要细节时 `grep`：`server/HANDOFF_M6.md`、`server/protocol.yaml`（327 KB / 262 KB，
   **不要整读**）。

## 基线（动手前、提交前都必须全绿）

```bash
cd server
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build
rm -f /tmp/vs.db
./build/pkq-server --port 12384 --http-ports 12480 --advertise-ip 127.0.0.1 --db /tmp/vs.db > /tmp/vs.log 2>&1 &
python3 tools/vertical_slice.py 12384 vsi$RANDOM    # 27 条断言
pkill -f "port 12384"
python3 tools/persistence_check.py                  # 五阶段 18 条断言（自起自停服务端）
```

两个脚本都要**同一个 db 连跑两遍全绿**：榜单已经持久化，断言不许再假设空榜。

## 任务（M7，按顺序，一块一个提交）

1. **P0-2 schema 迁移**：`PRAGMA user_version` + 分步迁移。现在建表全是
   `CREATE TABLE IF NOT EXISTS`，给旧库加列不会生效。
   判据：旧格式 db 启动新二进制 → 数据不丢、新列有默认值、`user_version` 递增；
   断言写进 `tools/persistence_check.py`。
2. **P0-3 离线能量恢复**：`role.energy_updated_at`，登录按 `360s/点` 补齐（余数留着），
   在线 tick 复用同一算法，删掉 `tick_ % kTicksPerEnergy` 特例。
3. **P1-1 前回战报留档**（`world_boss_history`）、**P1-2 赛季参数进表**。

规矩：**一个会话 = 一个可交付**（实现 + 断言 + 文档 + 提交），不要攒着。

## 硬环境

- 仓库 `~/pi-cwd/20261023/pkq`，服务端在 `server/`；分支 `main`，HEAD `005ec99`。
- 服务端已在跑：`./build/pkq-server --port 12381 --http-ports 80,11010,12380 --db data/pkq.db`
  （`PKQ_NANM_STATE=4`，没开 `PKQ_NANM_REWARD_DEMO`）。
- 模拟器 `emulator-5554`（`-gpu swiftshader_indirect`），客户端
  `net.crimoon.pm.quickgame`（fix27，md5 `64e87d88f2ceff93a39505c58d798c50`）；
  当前停在 队伍 → 布阵 界面，会话是活的。
- `export PATH="$HOME/android-sdk/platform-tools:$PATH"`；Frida 用 `~/pkq-venv/bin/python`。

## 会浪费你半天的坑

- 改服务端代码 → `pkill -f "pkq-server --port 12381"` 再起，否则手机连的是旧进程；
  **服务端一重启手机会话就死**（客户端只重连、不重发 `cs_account_login`）→
  必须跟一次 `bash tools/m5_launch.sh`（约 3 分钟）冷启动。
- `state 2` / `state 4` 的 UI 只在**面板创建时**渲染一次，换 state 只能冷启动。
- 别用 Frida 强拆节点（crash）或直调 `cs_nanm_open`（掉进重连循环）。
  Frida 也按名字 attach 不到：`adb shell pidof` 取 pid 再 `d.attach(pid)`；
  模块名是 `libgame.so`。
- 服务端推 **`0x3082` 会把世界BOSS 面板推成战报窗**（那个 handler 是
  `removeALLMessage` + 建战报）；排名行是 **`0x308B`**（就一个 `u16`）。
- 提交信息用英文 Conventional Commits：一行标题 + 空行 + `-` 列表正文；
  会话结束时只更新 `HANDOFF_NEXT.md` 的 §1/§5/§8。
