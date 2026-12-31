# 代码规范（Google C++ Style Guide 落地版）

> 上位规范：<https://zh-google-styleguide.readthedocs.io/en/latest/google-cpp-styleguide/contents.html>  
> 适用范围：新建 C++ 服务端（`server/`）与离线 C++ 工具。  
> 补充约定：离线 Python 工具遵循 PEP 8（4 空格）；客户端 TypeScript 遵循 Google TypeScript Style（ESLint `eslint-config-google` 或等价严格配置），见本文附录 A。  
> 沟通与产物约定（全局规则）：**代码、代码注释、提交信息一律用英文**；需求文档、设计文档、评审意见用中文。

本文件把 Google 指南转化为可机器检查（`clang-format` / `clang-tidy` / 编译告警）和可人工 Review 的硬规则。任何偏离指南的特殊情况必须在 PR 描述中说明理由，由 Reviewer 明确批准。

---

## 1. 工具链强制配置（CI 必跑，不过不能合入）

### 1.1 `.clang-format`（放在 `server/.clang-format`）

严格对齐 Google 风格（行宽采用 Google 标准 80 列，而不是沿用旧仓库的 100）：

```yaml
---
BasedOnStyle: Google
Language: Cpp
Standard: c++20
ColumnLimit: 80
IndentWidth: 2
ContinuationIndentWidth: 4
UseTab: Never
TabWidth: 8
PointerAlignment: Left
DerivePointerAlignment: false
NamespaceIndentation: None
AccessModifierOffset: -2
BreakBeforeBraces: Attach
AllowShortFunctionsOnASingleLine: Empty
AllowShortIfStatementsOnASingleLine: Never
AllowShortLoopsOnASingleLine: false
AlwaysBreakTemplateDeclarations: Yes
BinPackParameters: false
BinPackArguments: false
AllowAllParametersOfDeclarationOnNextLine: false
BreakAfterOpenBracketFunction: true
BreakBeforeCloseBracketFunction: true
BreakFunctionDeclarationParameters: true
BreakFunctionDefinitionParameters: true
WhitespaceSensitiveMacros: [TEST, TEST_F, TEST_P, TYPED_TEST, TYPED_TEST_P]
BreakConstructorInitializers: AfterComma
IncludeBlocks: Preserve
SortIncludes: Never
```

> 说明：`SortIncludes: Never` 配合 §2.1 人工保持分组顺序（对应头文件必须在第一组），避免 `clang-format` 把不同优先级分组重排在一起。函数声明与定义均强制每个参数独占一行、右括号单独成行；GoogleTest 的 `TEST*` 宏加入 `WhitespaceSensitiveMacros` 以保持单行。

### 1.2 编译器告警与静态检查

- 编译选项（仅项目代码，第三方库 include 标为 `SYSTEM`）：
  - GCC/Clang：`-Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Woverloaded-virtual -Wno-unused-parameter`
  - Debug 开启 `_GLIBCXX_ASSERTIONS`（或 libc++ 对应断言宏），尽早暴露越界和非法迭代器访问。
  - 不在构建配置中强制全局 `-fno-exceptions`（以便链接 Beast / nlohmann 等第三方实现），但**项目源码禁止主动 `throw`**（见 §4）。
- CI 每次 PR 执行：
  1. `clang-format --dry-run --Werror` 检查全部改动的 `.h` / `.cc`；
  2. `clang-tidy` 跑项目源码（开启 `bugprone-*`、`performance-*`、`portability-*`、`modernize-use-nullptr`、`modernize-use-override`、`readability-container-size-empty`、`readability-redundant-smartptr-get`、`cppcoreguidelines-pro-type-cstyle-cast`、`cppcoreguidelines-owning-memory`）；
  3. Debug 构建（GCC 或 Clang）+ ASan/UBSan 构建测试全绿。

---

## 2. 头文件、包含与命名空间

### 2.1 文件命名与头文件保护

- 文件名全部小写 + 下划线：`byte_reader.h` / `byte_reader.cc`，测试文件 `byte_reader_test.cc`。C++ 源文件与头文件统一使用 `.cc` / `.h` 后缀，不使用 `.cpp`。
- 每个类或紧密相关的一组类型一对文件；文件名清晰具体，不使用 `utils.h`、`common.h` 这类大杂烩名字（确属模块内部通用的小型值类型除外，且不超过 200 行）。
- 头文件使用 include guard，名字基于**相对项目根目录路径**全大写：

```cpp
#ifndef PKQGO_SERVER_SRC_WIRE_BYTE_READER_H_
#define PKQGO_SERVER_SRC_WIRE_BYTE_READER_H_

// ...

#endif  // PKQGO_SERVER_SRC_WIRE_BYTE_READER_H_
```

- 不使用 `#pragma once`（指南优先标准 include guard）。
- 头文件必须**自足**（能独立作为第一个 `#include` 编译通过）；在 CMake 中为 `include/` 或 `src/` 配公共 include root，`#include` 使用从 include root 起的完整路径（如 `#include "wire/byte_reader.h"`），禁止 `../../` 相对 include。

### 2.2 `#include` 顺序

严格按以下 4 组排列，组内字母序，组间空一行（`clang-format` 中 `IncludeCategories` 如手工排则保持此序）：

1. 本 `.cc` 对应的头文件（如 `wire/byte_reader.cc` 第一行 `#include "wire/byte_reader.h"`）；
2. C 系统头文件（`<stdint.h>`、`<sys/types.h>` 等；优先使用 `<cstdint>` 等 C++ 版本）；
3. C++ 标准库头文件（`<span>`、`<string>`、`<vector>` 等）；
4. 第三方库头文件（`<boost/asio.hpp>`、`<nlohmann/json.hpp>` 等）和本项目头文件（`<...>` 用于三方，`"..."` 用于本项目头文件，或项目内统一约定并写入本文，默认三方 `<...>`、项目 `"..."`）。

- 能前置声明（forward declare）就不要在头文件 `#include` 重型头（如 `<boost/asio.hpp>` 只允许出现在 `src/net/` 内部 `.cc` 或 PImpl 头中）。
- 不为只用一次的短类型滥用前置声明导致接口含糊；头文件声明的类型必须在编译时自足。

### 2.3 命名空间

- 命名空间按“组织 → 产品 → 领域”分级：最外层统一 `mkgl`，其下一层统一 `pkqgo`，子命名空间与目录一致（如 `namespace mkgl::pkqgo::wire`），全部小写。
- 头文件顶层作用域**禁止 `using namespace ...;`**，也禁止 `using std::string;` 等污染使用方的声明。确需命名空间别名时在函数/类内部短范围使用，或使用命名空间别名 `namespace pb = ...` 于 `.cc` 文件顶部匿名命名空间外。

---

## 3. 命名规则（严格按指南）

| 实体 | 规则 | 正例 | 反例 |
|---|---|---|---|
| 文件 | 全小写 + 下划线 | `byte_reader.cc` | `ByteReader.cc`、`byte_reader.cpp` |
| 类型（class/struct/enum/typedef/别名/模板参数） | 大驼峰 `PascalCase`，无下划线 | `ByteReader`、`SessionContext` | `byte_reader_t`、`TSession` |
| 常规函数 / 方法 | 大驼峰 `PascalCase`；缩写词当普通单词首字母大写 | `ReadUint16()`、`DecodeFrame()` | `read_u16()`、`decodeWS()` |
| 取值 / 设值函数 | 与成员变量同名风格匹配 | `pos()` / `set_pos(size_t pos)` | `GetPos()` / `SetPosition()`（非简单访问器除外） |
| 普通变量 / 函数参数 | `snake_case`，有描述性、不乱缩写 | `byte_count`、`session_id` | `byteCount`、`bc`、`cnt_1` |
| 类成员变量 | `snake_case_`（结尾单下划线） | `cursor_`、`ok_` | `m_cursor`、`cursor` |
| 结构体成员变量 | `snake_case`（不加尾下划线） | `total_size`、`flags` | `m_total` |
| 常量 / `constexpr` / `enum class` 值 | `k` 开头大驼峰 `kCamelCase` | `kMaxFrameBytes`、`kOk` | `MAX_FRAME_SIZE`（不用宏常量）、`k_max_size` |
| 枚举类型 | 类型名 `PascalCase`，一律 `enum class` | `enum class AuthResult { kOk, kDenied };` | C 风格裸 `enum` |
| 命名空间 | 全小写 | `namespace mkgl::pkqgo::net` | `namespace PKQGO_Net` |
| 宏（原则上禁用） | 全大写 + 下划线；仅限头文件保护与极少数构建开关 | `PKQGO_ENABLE_LEGACY_TCP` | `#define kMaxSize 1024` |

补充：

- 禁匈牙利命名法（`iCount`、`pszName`、`m_pPic` 等）；协议/CB 里的原始字段名 `m_p*` 只允许出现在文档和离线映射表里，**不用于 C++ 变量名**。
- 不新造与 STL/标准库同名的通用命名（`vector.h`、`string.h`、`time.h` 文件名也避免与系统冲突）。

---

## 4. 错误处理与异常（Google 禁异常原则的可行落地）

Google 指南禁止用异常表达错误。本项目落地为：

1. **项目代码禁止 `throw` 业务异常**。模块之间、handler、domain、repository 的错误通过返回值表达：
   - 只关心成败和错误码：`Status`（轻量值类型，含 `bool ok()`、`ErrorCode code()`、`std::string_view message()`）；
   - 关心返回值和错误：`Result<T>`（C++20 自实现约 60 行的小型值类型，内部封装 `std::variant<T, Status>`，失败分支保存非 ok 的 `Status`，提供 `ok()`、`*` 取值、`error()`；不可拷贝的类型用 `Result<std::unique_ptr<T>>`）；
   - 基础 `ErrorCode`：`kOk`、`kInvalidArgument`、`kNotFound`、`kAlreadyExists`、`kPermissionDenied`、`kUnavailable`、`kInternal`；后续模块只能追加新值，不复用旧值含义；
   - 协议解包：`ByteReader` 的**粘性错误模式**（`reader.ok()` 变 false 后后续读取均为无副作用空操作），函数末尾统一 `if (!reader.ok()) return ...;`。
2. **禁止在构造函数里做可能失败的工作**：构造函数保持 trivial 或只保存参数；需要资源/校验的对象使用静态工厂 `static Result<T> Create(...)` 或 `bool Init()`。析构函数绝不失败、绝不抛异常、绝不阻塞网络或写库。
3. **第三方库边界的窄范围兜底**：仅允许在 `net/`（Beast/nlohmann 同步调用如不用 error_code 重载时）或 `main()` 最外层出现 `try { ... } catch (const std::exception& e)`，并立即转成 `Status` 或错误码日志；绝不让异常跨模块或跨线程传播。
   - `nlohmann::json` 解析统一使用 `json::parse(text, nullptr, /*allow_exceptions=*/false)`，显式检查 `j.is_discarded()`。
   - `Boost.Asio` / `Beast` 优先使用带 `boost::system::error_code&` 参数的错误码重载。
4. **禁止用 `abort()` / `exit()` 处理玩家输入或网络数据错误**。`LOG(FATAL)` / `std::abort` 只允许在：启动时配置/迁移不可恢复、核心不变式被内部编程错误破坏（且需先确认不是外部输入可触达）。

---

## 5. 内存、所有权与生命周期（防悬垂重点）

- **禁止裸 `new` / `delete` / `malloc` / `free`**。需要堆分配所有权时用 `std::unique_ptr<T>` + `std::make_unique<T>()`。
- `std::shared_ptr<T>` 只用于**真实共享所有权**（典型场景：只读配表快照 `std::shared_ptr<const TableSnapshot>`、Asio 长连接对象自生命周期）；禁止用 `shared_ptr` 偷懒传递普通对象。
- **原始指针 `T*` 与引用 `T&` 一律不拥有对象**：
  - 参数语义明确非空且不保存时用 `T&`；可能为空用 `T*`；不修改用 `const T&` / `const T*`。
  - 成员变量保存原始指针时必须在头文件成员声明上方注释 `// Non-owning, outlives this.` 写明谁保证它先死/后死（`outlives this` 或生命周期上界）。
- **`std::string_view` / `std::span` 生命周期铁律**：只在“立即读取并返回/拷贝结果”的函数参数上使用，**绝不把指向临时字符串、栈缓冲区或可能缩容的 `std::vector` 的 `string_view`/`span` 存成成员变量**。跨消息或跨线程保存数据必须拷贝进 `std::string` / `std::vector`。
- 所有继承体系的基类析构函数声明为 `virtual`（`virtual ~IFeatureModule() = default;`），被重写方法写 `override`（类标 `final` 时仍建议显式 `override`）。
- 单参数构造函数和类型转换运算符必须加 `explicit`；没有自定义理由时显式 `= delete` 拷贝或 `= default` 移动，不依赖编译器默认生成的含指针浅拷贝。
- 优先按值或返回值返回结果（NRVO / move 交给编译器）；输出参数放在所有输入参数之后（如 `Status Write(const T& in, std::vector<std::byte>* out)`），非空输出参数优先用引用；如果返回结构体能更清晰表达结果，就不用多个输出参数。
- 涉及数值窄化（`uint64_t` → `uint32_t`、`size_t` → `uint16_t`）必须先做上界检查再 `static_cast`，禁止隐式窄化（编译开启 `-Wconversion` 局部治理后逐步收紧）。

### 5.1 Asio 异步生命周期特殊规则（强制）

- 所有挂到 Asio/Beast 异步操作的回调**禁止 `[&]` 全引用捕获**；必须显式写出捕获列表（如 `[self = shared_from_this(), timer](boost::system::error_code ec, size_t n)`）。
- 会话类对象继承 `std::enable_shared_from_this<Session>`（初始化完成后在 `Start()` 中调用，禁止在构造函数里调用 `shared_from_this()`），在异步回调中通过 `weak_from_this()`（C++17+）锁定后再访问，防止会话已析构后回调访问悬垂 `this`。
- 所有定时器、socket 取消回调最终投递回该会话所属的 `asio::strand`，保证状态串行化修改。

---

## 6. 类、继承、函数与 C++20 特性约束

### 6.1 结构体与类

- `struct` 只放**纯被动数据**（公开成员、无不变式约束，如 `struct Point { int x = 0; int y = 0; };`）；需要维护不变量、有状态行为的用 `class`。
- 组合优先于继承；只继承接口基类（`IFoo`）或确实的 `is-a` 关系；禁止多重实现继承。所有成员函数默认私有辅助，最小化 `public` 面。
- 不使用多重继承中的虚继承。

### 6.2 函数与函数长度（直接服务代码 Review）

- **优先返回值，函数保持短小**：目标 ≤ 30 行；**超过 40 行必须思考拆分**（Google 指南标准）；单个非生成函数硬上限 **80 行**（纯 switch 查表映射或纯字段初始化且难以拆得更清晰的，需在函数上方注释原因并由 Reviewer 认可）。
- 嵌套层级 ≤ 4 层；优先**早返回（guard clause）**拍平深层 `if` 嵌套。
- 虚函数不使用默认参数（默认参数静态绑定容易出错）；普通函数慎用多个默认参数（可读性下降时改参数结构体）。
- 一个函数只干一件事：不要在一个函数里同时做“读 socket + 解析协议 + 改背包 + 写 SQL + 拼推送”。解析、规则、持久化、编码分函数写，Reviewer 才能各测各的。

### 6.3 现代 C++20 使用边界

- 使用 `nullptr`（禁 `NULL` / `0` 当指针）、`enum class`、`override` / `final`、`constexpr` / `consteval`（替代 `#define` 常量）、`std::optional`（表达可空值）。
- `auto` 仅在类型一目了然时使用（如 `auto it = map.find(k);` 或明确复杂迭代器类型）；**禁止用 `auto` 隐藏指针/智能指针所有权类型**（必须写 `const auto&` / `auto ptr` 明确为值时确认类型确实按值拷贝）。范围 for 循环默认写 `const auto& item : items`，需要修改用 `auto&`，需要拷贝小值类型才写 `auto item`。
- 结构化绑定 `auto [key, value] = ...` 可用在局部简单场景；结构化绑定跨函数返回引用时注意生命周期。
- `std::span` 用于连续字节/数组视图，`std::string_view` 用于只读字符串入参（遵守 §5 生命周期规则）。
- 模板与概念（Concepts）只在消除明显重复且错误信息清晰时使用；业务代码禁止深度模板元编程和宏魔法。

---

## 7. 格式与排版细则（Google 格式 + `.clang-format`）

- 缩进只用 **2 个空格**，禁止 Tab；标准行宽 **80 列**（`#include`、头文件保护、不可拆 URL 注释除外，URL 尽量单独一行注释）。
- 函数/类/控制流左大括号放行尾（Attach），右大括号独立成行；`if` / `for` / `while` / `switch` **即使只有一行也必须带大括号**（防苹果 `goto fail` 式维护 bug）。
- 运算符前后空格规则交给 `clang-format`；指针/引用星号靠左 `int* p`（`PointerAlignment: Left`）。
- 布尔长表达式断行时 `&&` / `||` 放行尾（Google 惯例，与 `.clang-format` 保持一致）。
- 源文件编码 UTF-8；源码与注释用英文（ASCII 优先；字符串里确需中文错误提示时，必须走统一文案表或 UTF-8 字符串，注释不写中文）。

---

## 8. 架构红线（与 Google 规范同等重要，Review 必查）

1. **依赖方向单向**：`base` → `wire` → `protocol` / `storage` → `domain` / `battle` → `modules/<feature>` → `net` 适配与 `main`。
   - `domain/` 和 `battle/` **禁止** `#include` 任何网络库、socket、SQLite 头文件；
   - 玩法模块 A **禁止** `#include "modules/B/...h"` 任何模块 B 的内部头；只允许通过 `modules/api/` 暴露的窄接口或类型化领域事件交互。
2. **线程与状态归属**：领域对象只允许在逻辑线程访问；IO 回调不许直接改 `Player`/背包/货币；任何网络推送帧必须在对应 SQLite 事务 **commit 成功之后**进入 Outbox。
3. **协议输入不可信**：所有来自网络的 `count`、长度、索引必须先验证边界再开容器/循环；禁止把网络输入直接喂给 `new T[count]` 或 `reserve(count)` 无上限分配（先按硬上限和剩余字节数双重限制）。
4. **无死代码/假实现**：禁止合入空 handler、返回全 0 的占位桩、被注释掉的大段旧代码、`// TODO: implement` 却开放入口的代码。每个 PR 要么实现完整闭环，要么不在注册表暴露入口。
5. **每个 PR 只干一件事**：不顺手格式化无关文件，不顺手重命名邻近无关变量，不顺手升级无关三方依赖。

---

## 附录 A：客户端 TypeScript 与离线 Python 简要规范

### TypeScript（`client/`）

- 缩进 2 空格，行宽 80～100（仓库统一 100，配 Prettier/ESLint 固化），分号明确，文件全小写短横线或下划线（客户端统一 `kebab-case.ts` 或全小写如 `byte-reader.ts`，选定一种后全仓统一，本文建议 `byte-reader.ts`）。
- 类型/类/接口用 `PascalCase`（接口不加 `I` 前缀，直接 `FeatureContext`），变量/函数 `camelCase`，模块内常量 `UPPER_SNAKE_CASE` 或具名导出 `const` 大驼峰遵循 ESLint Google 配置（选定后全仓一致）。
- `strict: true`；禁止显式 `any`（外部数据先用 `unknown` 校验收窄）；禁用 `eval` / `new Function`；禁用非空断言 `!` 滥用（确知非空时写明检查或局部封装）。
- 纯逻辑包（`wire`、`protocol`、`core`、`battle-view` 模型层）**禁止 `import ... from 'cc'`**（保证能在 Node/Vitest 直接运行）。
- 跨模块跳转只能走路由与公开 manifest，禁止 `import '../../other-feature/src/...'`。

### Python（`tools/`、黑盒测试）

- Python 3.12+，PEP 8（4 空格、行宽 ≤ 100），强制写类型标注（`from __future__ import annotations`），工具脚本尽量可重复执行（确定性输出，禁止未排序遍历写产物导致 diff 抖动）。
