# 72. 全局类对象：存储位置不改变对象表示

> 定位：B50 的完整存储与对象地址约定；只处理零初始化全局类对象。
> 读者：学习对象表示、静态存储期、按值与按引用返回的开发者。
> 审法：分开验证分配尺寸、表达式地址、副本独立性与引用身份。
> 名词版本：v1；语义 oracle 为本机 clang++-18，源码坐标来自本机 LLVM 工作树。

## §0 定位与能力清单

| 能力 | 修前实测 | 修后实测 |
|---|---|---|
| 全局三字段对象读写 | SIGSEGV，退出码 139 | 集成 60：37，与 clang 一致 |
| 全局对象按值返回 | SIGSEGV，退出码 139 | 集成 61：43，副本修改不影响原对象 |
| 全局对象按引用返回 | SIGSEGV，退出码 139 | 集成 62：47，引用修改写回原对象 |
| 普通标量、类指针 | 原路径 | 保持加载值，单测钉住 |
| 命名空间与 const 类对象 | 未统一全局取址 | 单测验证净化后的登记符号用于取址 |

## §1 理论背景

- [basic.stc.static]：全局对象具有静态存储期；存储必须覆盖完整对象，而不是固定一个机器字。
- [basic.start.static]：静态初始化中的零初始化与动态初始化是不同阶段。本批只实现零存储，不声称已实现全局构造调用。
- [basic.lval]、[expr.ref]：访问成员需要对象身份。minicc 内部把类表达式表示为地址，这是教学编译器的代码生成约定，不是 C++ 把类对象当作指针。
- [dcl.ref]：引用返回保留对象身份；按值返回生成独立结果对象。编译原理对应物是聚合值的地址表示和隐藏返回缓冲。

## §2 设计决策

### 2.1 两个根因分别收口

| 根因 | 原行为 | 新规则 |
|---|---|---|
| 存储尺寸 | 全局非数组通常只分配 `.quad 0`，即 8 字节 | 类对象使用 Sema 类表中的 `classLayout.totalSize` 发射 `.zero` |
| 表达式表示 | 全局变量统一 `movq`，读取对象首部 | 类对象 `leaq`，标量与指针继续 `movq` |

类类型判定复用 `bareClassType`，只剥顶层 const，不剥引用，不把类指针当作类对象。
尺寸从 `classTypes.at(type->name)` 读取，因为声明类型节点不必携带最终完整布局；不在 CodeGen 重算字段尺寸。
现有 ClassLayout 没有 alignment 字段，本批沿用全局 `.align 8`；完整对齐规则留给主线 L。

### 2.2 返回路径复用已有实现

`emitClassAddress` 的全局分支本来已经使用 `leaq`，按值返回源地址路径无需再加特判。
普通表达式入口 `visit(VarExpr)` 原来缺少该约定，本批补齐后，成员访问和引用返回共同恢复。
引用返回未改成 sret；按值返回仍使用已有隐藏缓冲与 `rep movsb`。

### 2.3 测试不能让错误被空白掩盖

集成 60 在 `g` 后放一个全局 `guard`。若把 g 的分配退回 8 字节，写末端字段会破坏 guard，运行得到 102。
这比仅检查对象末端读回可靠：越界写进数据段空白时，同址读回仍能得到正确值。
单测直接断言 `.zero` 的参数等于语义布局，避免依赖链接器恰好如何安排空白。

引用返回单测仅检查 `pick` 函数体。最初扫描整份汇编会误认 Sema 合成拷贝成员里的 `rep movsb`，造成假失败。
按值返回单测也限定函数体，防止合成成员里的复制指令掩盖真正返回路径缺失。

## §3 真实版多做了什么、为什么

- clang 的全局定义是有类型的 LLVM GlobalVariable，尺寸和对齐从目标 DataLayout 与 AST 布局派生，不用拼 `.zero` 文本。
- clang 的 `EmitDeclRefLValue` 返回 Address/LValue，对象身份与标量加载分层；minicc 用 rax 的约定区分两者。
- 真实 x86-64 ABI 能把部分小聚合放在寄存器返回；本项目继续对类值统一使用隐藏 sret，不能把它说成所有类的真实 ABI。
- 真实 C++ 还处理全局动态初始化、析构注册、线程局部存储、链接属性；本批均未实现。

## §4 clang 源码对照表

| clang 源码位置 | 本实现位置与简化 |
|---|---|
| `clang/lib/CodeGen/CodeGenModule.cpp:6364:EmitGlobalVarDefinition` | `src/codegen/codegen.cpp:CodeGen::generate` 的全局变量发射；只消费现有布局并零填充 |
| `clang/lib/CodeGen/CodeGenModule.cpp:6124:GetAddrOfGlobalVar` | 全局符号的 RIP 相对取址；无 LLVM Constant/Address 对象 |
| `clang/lib/CodeGen/CGExpr.cpp:3620:EmitDeclRefLValue` | `CodeGen::visit(VarExpr&)` 与 `emitClassAddress`；内部约定类值为地址 |

以上源码锚点已用 rg 核实函数定义，不移植上游代码。

## §5 可复现实验命令

```bash
cmake -S . -B build-linux -DCMAKE_CXX_COMPILER_LAUNCHER=ccache -DCMAKE_C_COMPILER_LAUNCHER=ccache
cmake --build build-linux -j6 --target minicc unit_tests
./build-linux/unit_tests --gtest_filter='GlobalClass.*'
ctest --test-dir build-linux -j6
clang++-18 -std=c++20 -emit-llvm -S tests/lang/test_basics_60_global_class.cpp -o /tmp/b50.ll
./build-linux/minicc tests/lang/test_basics_60_global_class.cpp -o /tmp/b50
/tmp/b50; printf 'rc=%s\n' "$?"
python3 tools/verify-global-class-mutations.py
```

| 验证 | 结果 |
|---|---|
| 新增单测 | GlobalClass.*：6/6 |
| 全量 ctest | 524/524，包含模板 01..10 红线 |
| clang / minicc 运行对拍 | 60：37 / 37；61：43 / 43；62：47 / 47 |
| 尺寸突变 | 单测红；集成运行 102 |
| 地址突变 | 单测红；集成 SIGSEGV，Python 返回码 -11 |
| 既有集成日志 | 194 份归一化临时输出路径后逐字节不变；新增 3 份，总数 197 |

突变脚本不把构建错误当成功：每种突变必须构建成功、集成编译成功，单测和运行两侧均红；最终恢复原文件并重建。

## §6 关键过程 ASCII 图

```text
Sema 完整类布局 ----> 全局对象完整零存储
                              |
全局类对象表达式 ----> 对象地址 +----> 成员偏移读写
                              +----> 按值返回：复制到独立缓冲
                              +----> 按引用返回：保留原地址

普通标量 / 类指针 ----> 加载所存的值（不改约定）
```

## §7 边界与观测点

- 不做全局动态构造与退出析构；多态对象的 vptr 初始化也属于后续初始化工作。
- 不做全局类对象显式初始化式的完整语义，包括拷贝初始化与构造调用；本批用例均为无初始化式的零存储对象。
- 不做全局引用变量的初始化与加载；只验证返回引用和局部引用别名。
- 不做对象布局、超常对齐、线程局部存储与跨翻译单元初始化顺序。
- 无新增前端语法与 Sema 日志；观测点是 `.zero` 尺寸、`leaq`/`movq`、运行退出码和相邻 guard。

## 演进记录

| 日期 | 版本 | 变化 |
|---|---|---|
| 2026-12-07 | v1 | B50：全局完整对象存储 + 类表达式地址；新增 6 单测、3 集成与双侧突变验证 |
