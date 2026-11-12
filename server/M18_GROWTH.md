# M18 精灵成长（资质/升级/进化/转生）

> 状态：**批 0 第一刀已落地**（`cs_ger_intelligence_up_preview` 0x2902，只读），
> 目标是把「详情」页的必崩修掉。升级/进化/资质的确认命令、转生还在后面。
> 路线图见 `PLAN_B.md` 批 0/1；入口与可达性证据在 `NEXT_STEP.md`
> 「2026-11-12 精灵成长面板前置确认」。

---

## 1. 入口与可达性（真机实测）

| 子面板 | 入口 | 状态 |
|---|---|---|
| 属性 / 升级 / 进化 / 资质 | 底栏 `队伍 (94,2119)` → 四个 tab `(94/245/397/543,1300)` | **可见可点**；升级/进化/资质 的确认按钮要材料才会发包 |
| 觉醒 / 晶体 | 节点树里有 label `(700/850,1300)` | **当前不画出来**，不可达，先不做 |
| 详情 | 左上图标（精灵详情层） | 会发 `0x2902`；**修好前必崩**，现在已不崩 |
| 出售 / 升星 | 未找到 | 可能在详情页/背包，待 0x2902 修好后进详情再确认 |
| 副宠 / 布阵 | `(854,1120)` / 右上 | 可见 |

---

## 2. `cs_ger_intelligence_up_preview` 0x2902 → 0x2903

### 请求

`TK_GerManager::cs_ger_intelligence_up_preview @0x1ea34d4`：

```
u64 gerUID        // 精灵的 uid（不是 type id），getGerDataByUID 的键
```

### 应答

`sc_ger_intelligence_up_preview @0x1ea35a4`：

```
u64 gerUID        // 必须回显！解析器第一件事就是 getGerDataByUID(uid)，
                  // 然后 `ldr x0,[x0,#0x120]` 没有任何空判断
u16 count
count × TK_ZItemAttribute::Read @0x1c91684
        { u8 serverAttrType, u8 serverAttrId, u32 value }
```

- `serverAttrType` 原样存到 `TK_ZItemAttribute+0x18`；
- `serverAttrId` 经 `PM_DataHelper::serverAttrToClientAttr @0x1252184` 映射后存 `+0x19`；
- `value` 存 `+0x1c`；
- 列表写进该精灵 `GerData+0x120` 的 CCArray（先 `removeAllObjects`）。

**为什么以前必崩**：零值桩回 10 字节全 0，第一个 u64 是 0 → `getGerDataByUID(0)`
返回 null → `[null+0x120]` 触发 `SIGSEGV fault 0x120`
（`TK_GerManager::sc_ger_intelligence_up_preview+68`，见 logcat）。

---

## 3. 服务端模型（切片 0.1）

`World::OnGerIntelligencePreview`：

- 读 `u64 ger_uid`，**原样回显**（不管有没有这只精灵，回显是崩溃防线）；
- 回 `u16 0`：资质模型还没做，先清空客户端的属性列表，页面能开、不显示预览行；
- 日志带 `owned=1/0`，方便以后核对 uid 是否属于该角色。

**为什么先发 0 行**：`count = 0` 时解析器直接跳过循环，不会碰任何属性结构；
等资质的数值模型（哪些属性、按什么比例）确定后再填，避免先画错数字。

---

## 4. 验收

- `vertical_slice` 步骤 24：用 `cs_ger_info` 拿到的精灵 uid 调 `0x2902`，
  断言 `echo == uid`、`rows == 0`、帧完整消费（**161 条**断言，原 160 + 1）。
- 真机（2026-11-12 09:4x，客户端冷启动后停在精灵详情层）：
  `tools/frida_ui_text.py` 找到入口后，用一段 frida 直接调
  `TK_GerManager::cs_ger_intelligence_up_preview(1)`：
  - 客户端 `call returned 1`；
  - `getGerDataByUID(1)+0x120` 的属性数组 `rows=0`；
  - 进程存活（pid 不变），服务端日志
    `[world] ger intelligence preview role=1 uid=1 owned=1 rows=0`。
- 结论：**0x2902 的帧布局正确、详情页不再崩**；属性预览内容还是空。

---

## 5. 缺口（下一刀）

1. **资质的数值模型**：`serverAttrToClientAttr` 的映射表、资质等级（优秀/极品 5 星…）、
   每级加成的属性行，决定了 `count × TK_ZItemAttribute` 要发什么。要先反编译
   `PM_DataHelper::serverAttrToClientAttr @0x1252184` 和资质的配置表。
2. **`提升资质` 的确认命令**：面板上有按钮，但当前材料不足/按钮灰，点不出包。
   需要先往库里播资质道具（`资质道具 20/20` 那一格），再抓真实命令。
3. **升级 / 进化 的确认命令**：同理，材料齐了才会发（预期是 `cs_ger_eat`、
   进化族），抓到后按真实布局实现。
4. **出售 / 升星入口**：这个界面没有，等详情页能开后再找；找不到就按 PLAN_B 降级。
5. **觉醒 / 晶体**：当前不可见，先不动。
6. **转生**：`ger_rank_god` / `ger_rank_second` 表在，但语义没解，属于批 1。

---

## 6. 复现

```bash
# 协议级
cd ~/pi-cwd/20261023/pkq/server
rm -f /tmp/vs.db && ./build/pkq-server --port 12384 --http-ports 12480 \
  --advertise-ip 127.0.0.1 --db /tmp/vs.db > /tmp/vs.log 2>&1 &
python3 tools/vertical_slice.py 12384 m18      # 161 条
pkill -f "port 12384"

# 真机：冷启动后停在精灵详情层，直接调客户端请求
bash tools/m5_launch.sh
~/pkq-venv/bin/python - <<'PY'
# TK_GerManager::getInstance @0x1ea4df0 / cs_ger_intelligence_up_preview @0x1ea34d4
# （完整脚本见 NEXT_STEP.md 2026-11-12 条目里的 frida 片段）
PY
```
