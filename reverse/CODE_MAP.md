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
| 函数体重建（`st_size` 框定） | 4–30 ms / 个 |
| 反编译 | 均值 **246 ms** / 个（`TK_GerManager` 121 个函数，4 线程 10 s 跑完） |
| 全库估算（88,395 个） | **≈5.8 CPU 小时** → 4 线程 ≈1.4 h，8 线程 ≈45 min |
| 完整分析（`-process` 无 `-noanalysis`） | 未测完；RSS 峰值观察 2.5 GB，`libgame.so` 44 MB，16 GB 够 |
| 单个函数产出 | 均值 ~6.9 KB 文本（`TK_GerManager` 样本） → 全库约 **0.6 GB** |

## 4. 已知限制（踩过的，别再踩）

1. **`-noanalysis` 会让非返回函数失去语义，控制流串到下一个函数。**
   典型症状：一个 `sc_*` 解析函数里，应答/发包的半截代码出现在
   `if (canary != ___stack_chk_guard) { ... }` 分支里。
   根因：`0x118e930` 这种 PLT 桩（`adrp/ldr/add/br`）没有 Function 对象，
   `__stack_chk_fail` 的非返回性来自 **relocation 建的 reference**，而 reference
   也是分析阶段才建。所以 `setNoReturn` 无处可设、桩也解不开。
   **正解是跑完整分析**（`-process` 不带 `-noanalysis`），它同时修好 PLT、非返回、
   数据类型、字符串引用——这是所有质量问题的共同根因。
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
5. `analyzeHeadless` 必须要 `JAVA_HOME`（Homebrew openjdk@21），否则报
   `Unable to prompt user for JDK path, no TTY detected`。

## 5. 第一个成果：`cs_ger_intelligence_up_preview` 的真实布局

这就是排队里的 ① 「精灵详情点『详情』必 SIGSEGV」。反编译直接给出了答案，
不用再猜：

```c
// TK_GerManager::cs_ger_intelligence_up_preview(unsigned long)
plVar1 = operator new(0x40);            // SocketRequest
cocos2d::CCObject::CCObject();
*plVar1 = 0x29f78b0;                    // vtable
puVar2 = operator new(0x28);            // SerBuffer
...
SerBuffer::WriteBegin();
SerBuffer::WriteUINT8 (puVar2, 0);
SerBuffer::WriteUINT16(puVar2, 0x2902); // cmd
SerBuffer::WriteUINT64(puVar2, param_2);// payload = gerUID，只有一个 u64
SerBuffer::WriteEnd();
*(undefined2 *)(plVar1 + 4) = 0x2903;   // 期望应答 cmd（SocketRequest+0x20）
SocketClient::Send(instance, plVar1);
```

结论：**请求 `0x2902` = 单个 `u64` gerUID，应答是 `0x2903`**（不是 `0x2902` 之后
顺延的猜测值，也不是带 status 的结构）。应答方 `sc_*` 的形状等完整分析跑完再取。

## 6. 下一步

1. 等 `reverse/ghidra/` 的完整分析跑完（日志 `/tmp/ghidra_analyze3.log`，
   完成标志是 `REPORT: Save succeeded`）。
2. 跑 §2 的 ③ ④（`filter=""`），得到全库 `readable/`。
3. 之后新增能力的顺序：`sc_*`/`cs_*` 的布局（服务端照着写）→ `TK_RoleData`
   的字段偏移 → 各 `PM_*Manager` 的数据模型。
4. `Probe.java` / `NoreturnProbe.java` 是诊断工具，不是流水线的一部分；
   怀疑某个函数边界或非返回性时再跑。
