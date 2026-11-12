# 客户端代码还原流水线（`libgame.so` → 可读 C）

> 目标不是改 APK，是把客户端**代码**取出来：符号、类结构、每个函数在读什么字段、
> 谁调用谁。模拟器和 frida 退化成"回归验证"，不再是唯一的信息来源。
>
> 现状（2026-11-12）：流水线打通并实测，`TK_GerManager` 全类已能产出可读代码；
> 全库一次性分析和批量反编译的耗时已量到（见 §3），工程在 `reverse/ghidra/`。

---

## 1. 为什么是反编译而不是重写

| 量 | 数字 |
|---|---|
| `libgame.so` 导出的 `STT_FUNC` 符号 | **88,395**（其中 88,024 带 `st_size`） |
| 导出符号总数（含数据/vtable） | 91,993，全部可 demangle |
| 游戏自有类（`PM_*` / `TK_*`） | **2,771** |
| 这些类的方法 | **51,639** |
| `Layer`/`Scene`（界面）类 | **876** |
| `.text` 段 | 42.7 MB |

手写复刻要用人类时间重造这 5 万个方法；反编译用**机器时间**把它们倒出来，
而且倒出来的是原代码的控制流。差两个数量级，方向相反。
所以：**要代码就去反编译，不要重写。**

反编译不能给你的东西也要说清楚：优化过的 aarch64 出来是伪代码，局部变量丢名字，
结构体是 `*(undefined8 *)(lVar2 + 0x120)`，**不能编译**。它能编译的替代品不存在。

## 2. 三步流水线

```bash
export JAVA_HOME=/opt/homebrew/opt/openjdk@21/libexec/openjdk.jdk/Contents/Home
GH=~/tools/ghidra_12.1.4_PUBLIC/support/analyzeHeadless
cd ~/pi-cwd/20261023/pkq

# ① 一次性导入（-noanalysis：只要符号，不要分析）。产出持久化工程 reverse/ghidra/
$GH reverse/ghidra libgame -import reverse/work/libgame_arm64.so -noanalysis

# ② 从 ELF .dynsym 导出每个函数的真实长度（反编译的边界靠它）
python3 server/tools/elf_symbol_sizes.py reverse/work/libgame_arm64.so \
        --out reverse/code/symbol_sizes.tsv

# ③ 批量反编译（filter="" 就是全库）
$GH reverse/ghidra libgame -process -noanalysis \
    -scriptPath server/ghidra-scripts \
    -postScript DecompileAll.java "" 0 4 reverse/code reverse/code/symbol_sizes.tsv

# ④ 把 mangled 名换成真名，整理成 readable/<Class>/<method>.c
python3 server/tools/decompile_index.py --code reverse/code --out reverse/code
```

上面 ②③④ 已经封成脚本，别手打（参数是位置参数、**不能带 `--` 前缀**，
`analyzeHeadless` 会把以 `-` 开头的当成自己的选项）：

```bash
bash server/tools/decompile_all.sh              # 全库
bash server/tools/decompile_all.sh TK_RoleData  # 单类
THREADS=8 bash server/tools/decompile_all.sh    # 8 个反编译器实例
```

脚本会在 `libgame.lock` 存在时**拒绝启动**——两个 headless 同时改一个工程会坏。

产物：

```
reverse/code/
  index.jsonl           每行一个函数：addr/ns/name/size/ms/ok/callers[]/callees[]
  src/<ns>/<name>.c     原始反编译体（名字是 mangled）
  readable/<Class>/<method>.c   demangle 后的可读版本（调用点也换成了真名）
  _failures.txt         反编译失败的函数
```

`callers`/`callees` 是从 **reference manager** 取的，不是从反编译文本正则出来的，
所以函数体失败也照样有调用关系。

## 3. 实测数字（2026-11-12，16 GB / 10 CPU）

| 项 | 值 |
|---|---|
| 导入 `-noanalysis` | 约 1–2 min，产出 84,368 个 Function 对象 |
| **完整分析**（`-process`，8 CPU） | **900 s = 15 min**，RSS 峰值 ≈4.3 GB，完成后函数数 84,368 → **91,819** |
| 全库反编译（91,819 个，8 线程） | **350 s ≈ 5.8 min**，均值 **28 ms CPU** / 个 |
| 产出 | `readable/` 326 MB + `src/` 321 MB + `index.jsonl` 28 MB |
| 失败 | 6 个（`_failures.txt`，12 行含重试） |
| mangled token 未命中 | **0** |
| 命名空间分布 | Global 16,347 / cocos2d 5,840 / std 1,264 / `<EXTERNAL>` 751 / **TK_RoleData 382** / ItemManager 245 / PM_AlubsManager 163 / TK_UnionManager 142 |

**注意时间差**：先跑完整分析再反编译，单函数从 246 ms 掉到 **28 ms**——因为分析阶段
已经把函数体、PLT、非返回、数据类型都建好了，反编译不用现场重建。所以
"先花 15 分钟分析" 是净赚，不是额外开销。

## 4. 已知限制（踩过的，别再踩）

1. **`-noanalysis` 会让非返回函数失去语义，控制流串到下一个函数。**
   典型症状：一个 `sc_*` 解析函数里，应答/发包的半截代码出现在
   `if (canary != ___stack_chk_guard) { ... }` 分支里。
   根因：`0x118e930` 这种 PLT 桩（`adrp/ldr/add/br`）没有 Function 对象，
   `__stack_chk_fail` 的非返回性来自 **relocation 建的 reference**，而 reference
   也是分析阶段才建。所以 `setNoReturn` 无处可设、桩也解不开。
   **正解是跑完整分析**（`-process` 不带 `-noanalysis`），它同时修好 PLT、非返回、
   数据类型、字符串引用——这是所有质量问题的共同根因，而且只要 **15 分钟**
   （§3）。分析后 `sc_ger_intelligence_up_preview` 的控制流立刻变干净，
   尾部只剩 `__stack_chk_fail(1)`，不再串到下一个函数。
   `st_size` 框定能保证函数体长度正确，但**不能**阻止反编译器顺着调用 fall-through
   走出函数体。
2. **`st_size` 表必须以 Ghidra 地址为键**：`address = imageBase + st_value`，
   `imageBase = 0x100000`。直接用文件 vaddr 查表会**静默命中别的符号的长度**
   （第一版就这样把一个 224 B 的函数框成了 16 B）。脚本现在会打
   `body mismatch want= got=` 来兜这个错。
3. **`pkill -f analyzeHeadless` 杀不掉分析**：那只是 bash 包装脚本，真正的分析在
   `java ... ghidra.Ghidra` 里。要停就 `pkill -9 -f ghidra.Ghidra`，否则会出现
   **两个分析同时改同一个工程**（本轮真的发生过）。之后删掉
   `reverse/ghidra/libgame.lock*`，并用 `-process -noanalysis` + `Probe.java`
   验一下工程还活着（应该是 84,368 个函数）。
4. `-noanalysis` 下 Ghidra 的名字是 **mangled**；不是坏了，用
   `tools/decompile_index.py` 还原（它复用了 `artifacts/allsyms.txt` 与
   `reverse/work/symbols_demangled.txt` 的行号对齐，91,995 条，未命中 token 数为 0）。
5. **重载函数会撞文件名。** 分析后的 index 里名字已经是 demangled 但没有参数表，
   于是 `Class::foo(int)` 和 `Class::foo(char*)` 都落到 `foo.c`，互相覆盖
   （第一版 91,819 个函数只剩 69,978 个文件）。`decompile_index.py` 现在只在
   **撞名时**给文件名追加地址（`foo_01fa35a4.c`），所以常见情况仍是
   `Class/method.c`，且一个都不丢（91,819 → 91,814，差的 5 个是 index 里
   地址+名字完全重复的行）。
6. `analyzeHeadless` 必须要 `JAVA_HOME`（Homebrew openjdk@21），否则报
   `Unable to prompt user for JDK path, no TTY detected`。
7. **虚函数 thunk 与真身同名时，真身会丢。** 典型例子：
   `PM_LayerGerHandBookRank::onServerMsgRecv` 的真身在 `0x16a4d48`（512 B，
   解析 `0x5aa6/0x5ab1/0x5abb/0x5abd`），非虚 thunk 在 `0x16a4f48`（8 B，
   只是 `onServerMsgRecv(this + -0x1b8, ...)`）；两者 demangled 同名，
   `readable/PM_LayerGerHandBookRank/onServerMsgRecv.c` 的头注释还是真身的
   （`size 512 bytes`）但函数体已经换成 thunk。**判断方法就这一条**：头部的
   `size` 与体量明显不符 / 头部注释体两个地址都出现过。
   **解法**：用 `server/ghidra-scripts/DecompileOne.java` 按地址单独反编译
   （`-process -noanalysis -postScript DecompileOne.java 016a4d48`，十几秒）。

## 5. 第一个成果：`0x2902` / `0x2903` 的完整布局

这是排队里的 ①「精灵详情点『详情』必 SIGSEGV」。反编译把整条链一次给全，
不用再猜（地址 `0x01fa34d4` / `0x01fa35a4`，都在
`reverse/code/readable/TK_GerManager/`）：

```c
// caller: PM_NodeGerIntelligence::onDetailClick   ← 「详情」按钮
undefined8 _thiscall cs_ger_intelligence_up_preview(TK_GerManager *this, ulong gerUID)
{
  req = operator_new(0x40);                      // SocketRequest
  buf = operator_new(0x28);                      // SerBuffer
  SerBuffer::WriteBegin(buf);
  SerBuffer::WriteUINT8 (buf, 0);
  SerBuffer::WriteUINT16(buf, 0x2902);
  SerBuffer::WriteUINT64(buf, gerUID);           // 只有一个字段
  SerBuffer::WriteEnd(buf);
  *(u16 *)(req + 0x20) = 0x2903;                 // 期望应答 cmd
  SocketClient::Send(SocketClient::getInstance(), req);
}

// reply: 由 TK_GerManager::onServerMsgRecv 派发
void _thiscall sc_ger_intelligence_up_preview(TK_GerManager *this, SerBuffer *buf)
{
  SerBuffer::ReadUINT64(buf, &gerUID);
  ger = getGerDataByUID(this, gerUID);
  CCArray::removeAllObjects(*(CCArray **)(ger + 0x120));   // 属性数组在 GerData+0x120
  SerBuffer::ReadUINT16(buf, &n);
  for (n) {
    attr = operator_new(0x20);                   // TK_ZItemAttribute
    TK_ZItemAttribute::Read(attr, buf);
    CCArray::addObject(*(CCArray **)(ger + 0x120), attr);
  }
}
```

`TK_ZItemAttribute::Read`（`readable/TK_ZItemAttribute/Read.c`，6 字节/条）：

```c
SerBuffer::ReadUINT8 (buf, this + 0x18);   // slotIndex
SerBuffer::ReadUINT8 (buf, &raw);          // 服务端 attr id
this[0x19] = PM_DataHelper::serverAttrToClientAttr(raw);
SerBuffer::ReadUINT32(buf, this + 0x1c);   // value
```

所以线上布局是：

```
0x2902  in : u64 gerUID
0x2903  out: u64 gerUID
             u16 n
             n × { u8 slotIndex, u8 type(服务端 id), u32 value }
```

`serverAttrToClientAttr` 是 30 对静态表（`DAT_0247a4f8`，60 个 int，

```python
struct.unpack_from('<60i', elf, 0x247a4f8 - 0x100000)
```

），已经 dump 出来并落在 `PM_DataHelper/serverAttrToClientAttr.c`：

```
2→1 3→2 4→11 5→12 6→7 7→8 8→9 9→10 10→13 11→14 12→15 13→16 14→3 15→4
16→5 17→6 18→21 19→22 20→17 21→18 22→19 23→20 24→23 25→24 26→25 27→26
28→27 29→28 61→34 62→35
```

**下一步照这个实现 0x2903 即可**，`getGerDataByUID` 找不到时的分支还要再看一眼
（`lVar2 + 0x120` 在 `lVar2 == 0` 时就是那个 `fault 0x120`）。

---

## 7. 协议表自动提取（`tools/proto_extract.py`）

代码到手之后，**命令行布局不再需要"一个会话反一条"**。整张表从四个机械形状里读出来：

| 形状 | 来源 | 用途 |
|---|---|---|
| `registerResponseObject(client,(fn*)0xNNNN,(CCObject*)handler)` | 43 个 `*::RegisterProto` | cmd → 派发函数（权威，但只覆盖 352 条） |
| `WriteUINT16(buf,cmd)` + `*(req+0x20)=reply` | 1,255 个 `cs_*` | 请求方向：cmd / payload / 期望应答 |
| `switch(id) { case 0xNNNN: … }` | **2,362 个 case** / 1,173 个函数 | cmd → 处理函数（真正的主力） |
| handler 自身的 `Read*` 序列 | 1,405 个 handler | 应答 payload 的字段顺序与类型 |

```bash
python3 server/tools/proto_extract.py --code reverse/code          # 全表
python3 server/tools/proto_extract.py --code reverse/code --cmd 0x2d5b
python3 server/tools/proto_extract.py --code reverse/code --missing
```

产出 `reverse/code/protocol.{jsonl,md}`（已 gitignore，8 秒重建）。

**实测覆盖**：1,255 个请求、1,416 个应答、**1,122 对请求↔应答通过 `expects` 完全对上**、
2,670 个不同 cmd。

**准确率**：拿已经真机验过的 14 条命令交叉核对，**13 对 / 1 错**。核对方式是
`--cmd` 出来的 `handler` 和 `M13/M14/M15/M16/M17` 文档里写的处理函数比：

```
0x2a32 sc_pvp_get_list          OK     0x4e88 sc_task_get_info            OK
0x2a35 sc_pvp_fight             OK     0x29d1 sc_shop_buy                 OK
0x27f6 sc_battle_dojang_info    OK     0x2903 sc_ger_intelligence_up_...  OK
0x2976 sc_item_update           OK     0x2d5c sc_gather_manual_collect_.. OK
0x3073 sc_nanm_init_state       OK     0x2d55 sc_gather_manual_info_for_. OK
0x4207 sc_dSign_info            OK     0x420d sc_dSign_get_sevenReward   OK
0x420f sc_dSign_get_monReward   OK     0x2975 ItemManager::getInstance  WRONG
```

**已知限制（务必读）**：

1. **同一个常量会出现在多个 switch 里**（层级自己的 `onServerMsgRecv` 会对少数推送
   注册兴趣），所以每个 cmd 可能有多达 7 个候选：1 个候选的 712 条、2 个的 539 条、
   3 个的 113 条，其余 52 条。排序打分是
   `*onServerMsgRecv`(+4) > `RegisterProto` 登记过(+3) = 名字含 `sc_`(+3) >
   真有 `Read*` 序列(+2)，但**不是证明**，只是启发。每条记录带
   `confidence.candidates`，`protocol.md` 里多候选的会标「(歧义 N)」。
2. **`0x2975` 是唯一的已知错例**：`PM_LayerFormationEquipGrow::onServerMsgRecv`
   也有 `case 0x2975`，臂里先调 `ItemManager::getInstance()`，于是抢在全局的
   `ItemManager::sc_item_new` 前面。要修得让"层级的 onServerMsgRecv"降权（它们的
   臂通常只有一两个 case），这个还没做。
3. **`RegisterProto` 只登记了 352 条**，别把它当全量清单——主力是 switch 的 case。
4. payload 是**顶层**顺序；嵌套结构（`TK_ZItemAttribute::Read` 这种）在
   `readable/<类>/Read.c` 里，工具不会自动展开。

## 6. 下一步

1. ~~等完整分析~~ **已完成**（900 s）；~~跑全库反编译~~ **已完成**
   （91,819 个函数，350 s，`reverse/code/readable/`）。
2. 之后新增能力的顺序：`sc_*`/`cs_*` 的布局（服务端照着写）→ `TK_RoleData`
   的字段偏移 → 各 `PM_*Manager` 的数据模型。
3. `Probe.java` / `NoreturnProbe.java` 是诊断工具，不是流水线的一部分；
   怀疑某个函数边界或非返回性时再跑。
4. 增量重跑用 `bash server/tools/decompile_all.sh <类名>`；工程已经是分析过的，
   只反编译目标类只要几秒。
