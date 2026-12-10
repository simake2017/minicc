# TODO —— 未来优化与功能（待办）

> 活文档：完成一项打勾并注明完成日期与 learn 文档编号。
> 优先级判据延续项目定位——**可讲解、可观测优先**；每项给出理论点与 clang 参照。
> 历史主线（A~I）的大部分已完成，留存于 docs/ROADMAP.md 作复盘档案，不再更新。

## A. 后端优化（性价比最高，当前代码生成是学生水平）

代码生成现为栈机式求值（push/pop + SIB 寻址），无寄存器分配、无优化 Pass。
这是与真实小型编译器（tcc 等）差距最大的一块。

| 优先级 | 项 | 理论点 | clang/LLVM 参照 | 验收 |
|---|---|---|---|---|
| ★★★ | **线性扫描寄存器分配** | 活跃区间、空闲列表、spill 代价 | RegAllocLinearScan.cpp | 帧内 push/pop 对数下降；既有 160 份基线汇编允许整体漂移一次（申报后重刷） |
| ★★★ | **窥孔优化** | 冗余 mov 消除、常量操作数折叠、跳转链收敛 | 传统编译教材 Peephole | 每条模式配正负用例 |
| ★★☆ | 死代码消除 | 不可达块（恒定条件已折） | — | `if(false){...}` 不产生代码 |
| ★★☆ | 公共子表达式消除（基本块级） | 可用表达式数据流 | Muchnick §13 | 对拍运行结果不变 |
| ★☆☆ | 尾调用优化 | sibling call 约定 | TailRecursionElim.cpp | 自测递归不爆栈用例 |

## B. 语言广度（C++ 覆盖率扩展）

### B1. 语言核心

| 优先级 | 项 | 理论点 | clang 参照 |
|---|---|---|---|
| — | **运算符重载（已升格为主线 M 批 M0）** | 成员/非成员重写集（rewrite candidate） | 见 [ROADMAP §0.3](docs/ROADMAP.md)；★ 它是 STL 还原的头号门槛 |
| ★★★ | **lambda** | 闭包转换：匿名类 + `operator()` + 捕获列表 | SemaLambda.cpp |
| ★★☆ | constexpr 函数 + if constexpr | [dcl.constexpr] 常量求值器（解释器雏形） | ExprConstant.cpp（clang 常量求值器） |
| ★★☆ | 函数默认实参 | [dcl.fct.default] 缺省实参在调用点回填 | SemaDecl.cpp |
| ★★☆ | multi-declarator `int a = 1, b = 2;` | 声明符列表 | ParseDecl.cpp |
| ★★☆ | 类外成员定义 `int C::f() const {}` | 限定名决议 + const 成员 | SemaDeclCXX.cpp |
| ★☆☆ | 函数形参里的 decltype 依赖表达式 | 依赖上下文两段式 | SemaType.cpp |
| ★☆☆ | `operator|` / `operator||` 那半边 | — | — |

### B2. 深水区（选做）

| 优先级 | 项 | 理论点 | clang 参照 |
|---|---|---|---|
| ★☆☆ | 异常 | Itanium EH ABI：personality、LSDA、zero-cost 展开 | libunwind + CGException.cpp |
| — | **虚继承（已升格为主线 L 批 L3）** | 虚基类偏移表 + 共享子对象 + 最派生类构造 | 新增 `## L` 组，见 [ROADMAP §0.2](docs/ROADMAP.md) |
| ☆☆☆ | 概念约束 `requires` | 原子约束合取规范化 | SemaConcept.cpp |

## C. 语义精度（收口已记录的宽方向边界）

设计取向是「宁宽勿窄、响亮拒收」，以下边界从宽改严：

| 优先级 | 项 | 出处 |
|---|---|---|
| ★★☆ | const 写检查（`const a.v = 5` 现放行） | CLAUDE.md ROADMAP ⑥ |
| ★★☆ | 变量遮蔽模板名的精确裁决（现登记即可见） | spec OOS 3 |
| ★★☆ | 派生类到基类的引用绑定 `Base& b = d;` | learn/36 §7 |
| ★★☆ | 转换等级排序 [overload.icp]（整数提升 vs 转换） | learn/36 §7 |
| ★☆☆ | `using Base::f;` 把隐藏名字拉回来 | learn/36 §7 |
| ★☆☆ | 限定名调用成员函数 `d.Base::f(2)`（B21 只管数据成员） | learn/36 §7 |
| ★☆☆ | `v[i]` 值类别按 `at()` 返回类型判定（现按节点种类判） | learn/36 §7 |
| ★☆☆ | 裸名常量表加作用域链（现内层覆盖外层） | learn/40 边界 |

## D. 模板机制补全

| 优先级 | 项 | 理论点 | 参照 |
|---|---|---|---|
| ★★☆ | 形参包 `class... Args` + 包展开 | 模式匹配式替换 | SemaTemplateVariadic.cpp |
| ★★☆ | NTTP 偏特化模式（`Box<int, N>`） | 值位模式合一 | SemaTemplate.cpp |
| ★★☆ | `template<auto V>` 的偏特化模式 | 形态即类型 | — |
| ★☆☆ | 模板位默认实参 `template<template<class> class C = Box>` | [temp.param] | — |
| ★☆☆ | 类外定义特化成员 `template<> int Box<int>::f() {...}` | [temp.expl.spec] | — |
| ★☆☆ | 别名模板偏特化（语法糖决议） | [temp.alias] 边界 | learn/27 §5 |
| ★★☆ | **constexpr 函数调用作常量表达式**（`Box<foo()>` 现只到「不是常量表达式」） | [expr.const] 函数体解释执行 / 局部变量 / 递归 / 越界检查 | ExprConstant.cpp ｜ learn/75 §7 |
| ☆☆☆ | 非整型 NTTP（指针/引用/枚举/字面量类） | [temp.arg.nontype] 地址常量性 | ExprConstant.cpp |
| ☆☆☆ | 嵌套模板模板参数（depth > 1） | — | learn/33 §5 |

## E. 健壮性（让"响亮"更可信）

| 优先级 | 项 | 做法 | 验收 |
|---|---|---|---|
| ★★★ | **随机差分 fuzz** | 生成随机小程序（模板/继承/常量表达式组合），minicc 与 clang++-18 对拍 rc + 运行输出 | 每周跑一轮，分歧即新 BUGS 条目 |
| ★★☆ | ministl 对拍扩展 | map/set 已有 5000 步对拍；扩 unordered_map / ranges 视图。★ 与主线 M 的"双栖"验收合并：同一套用例**既在 clang 跑也在 minicc 跑** | 同框架 |
| ★★☆ | 错误恢复（panic 模式续编） | 同步点恢复，单文件报多个错 | 错例文件一次报全 |
| ★☆☆ | 字面量溢出自动升格（[lex.icon]/2） | 十进制超 int ⇒ long ⇒ long long | 与 clang 形态对拍 |
| ★☆☆ | `\x` / `\u` 转义 | 词法扩展 | 字符用例 |

## F. 工具链与可观测性

| 优先级 | 项 | 说明 |
|---|---|---|
| ★★☆ | `-g` 调试信息（DWARF 子集） | 行号表起步，可 gdb 单步 minicc 产物 |
| ★★☆ | 诊断带源码行打印（`~~~^` 波浪线） | 现仅行列号 |
| ★☆☆ | `--version` / `--help` | 正规 CLI 门面 |
| ★☆☆ | `-c` 多 TU 独立编译 + 链接器合并 | 自研链接器已就位，差驱动接线 |
| ☆☆☆ | 编译耗时统计（per 阶段） | 可观测性传统 |

## G. 文档与规范（骨架已落地，剩的是内容侧的欠账）

文档骨架已按 `docs/constraints/05`（族→技能归属与冲突裁决）+ `docs/constraints/06`
（骨架规范）落地，并有 `check-doc-standard.sh` + `verify-doc-mutations.sh` 做机器断言。
本组只列**内容侧欠账**（骨架已齐，但内容还需补/对齐）。

| 优先级 | 项 | 说明 | 出处 |
|---|---|---|---|
| ★★☆ | `docs/lines/` 扩到 10 条 | 现首批 3 条；按 line 技能"一条线 = 一条端到端子流程"继续切 | constraints/05 L7 |
| ★★☆ | `docs/business/**` 的「观测点」节补全 | 骨架已加，内容要与实际日志键对齐（现在只写了"看哪些日志"） | constraints/06 §1.1 |
| ★★☆ | learn 文档的「真实版多做了什么、为什么」补 clang 逐条对照 | 现多为概述，需落到具体函数级差异 | constraints/06 §3 |
| ★☆☆ | `docs/arch/` 再加 2~3 张 | 现 1 张（编译流水线）；可加"模板实例化流程""多继承布局" | constraints/05 L8 |
| ★☆☆ | `docs/upstream/` 再补上游机制科普 | 现 1 篇（标准库与头文件搜索） | constraints/05 L1 |
| ★☆☆ | 表格化契约（分类 × 是否支持 × 出处） | 散在各文档的"支持特性"清单合并成一张总表 | TODO 由来 |
| ★☆☆ | **判据⑦ 的人工抽查**：机器只查"有没有声明契约变更点"，查不出"声明得对不对" | 13 份 spec/design 的契约点是否名副其实，需人读一遍（与判据⑥ 同理：它挡路径漂移，挡不住语义漂移） | constraints/06 §2.0 |
| ★☆☆ | **降级区（ROADMAP §0.4，17 条语法面欠账）的条目补"做完要多久"** | 现在只有"是什么/为什么现在不做"，没有工作量估计 ⇒ 将来捡起来仍要重新评估 | ROADMAP §0.4 |

## L. 对象模型与布局原理（主线 L，★ 2026-11-20 用户定向）

> 学习目标从"模板机制"扩到"**C++ 原理 + 布局原理**"。
> 详版（原理问题 / 现状探针 / 落点 / 验收）在 **[ROADMAP §0.2 主线 L](docs/ROADMAP.md)** ——
> 本节只留执行序与一句话，避免两处清单漂移。

| 序 | 批 | 一句话 | 现状（2026-11-20 实测） |
|---|---|---|---|
| 1 | **L1 对齐与尺寸模型** | 引入 `alignment` + `sizeof`/`alignof`（Sema 折叠成常量）⇒ 布局第一次可以**与 clang 对拍** | `sizeof(D)` ⇒ `use of undeclared identifier 'sizeof'` |
| 2 | **L2 EBO + 平凡性判据 + 拷贝/移动语义** | `[class.prop]` 三条判据 + 空基类优化 + rule of five | `S b = a;` 不调用户的 `S(const S&)`（rc=1 / clang 11） |
| 3 | **L3 虚继承** | 虚基类偏移表 + 共享子对象 + 最派生类构造 | `struct D : virtual B` ⇒ 解析期拒收 |
| 4 | **L4 对象生命周期** | placement new / 显式析构 / `launder` / [basic.life] | 无显式析构调用，无存储期模型 |
| 5 | L5（可选） | 位域 + union（活跃成员） | 解析期都没有 |

★ 每批交付三件套：`docs/learn/NN` + 单测/集成用例（**与 clang 对拍**）+ 突变验证脚本。

## M. STL 还原与「自举」（主线 M，★ 2026-11-20 用户定向）

> 用户原话："**会逐渐还原 STL 中主要数据结构，从它们实际出发，理解 STL 编译器**"。
> 详版（探针表 / 批次 / 验收）在 **[ROADMAP §0.3 主线 M](docs/ROADMAP.md)**。
>
> ★ **先讲清方向**：`ministl/` 已经有 5826 行（vector / list / map / set / unordered_map /
> hash / algorithm / ranges / iterator / memory / type_traits / utility / function），
> **但它跑在宿主 clang++-18 上**（`ministl/tests/*.cpp` 是 gtest）。
> ⇒ 这条线**不是"从零写 STL"**，而是 **"让 minicc 自己编得过 ministl"** ——
> 库与编译器互为试金石，这才是"理解 STL 编译器"的实质闭环。
> 验收标准因此是**双栖**：同一份头文件既过 `clang++-18` 也过 `minicc`。

| 序 | 批 | 一句话 | 现状（2026-11-20 实测） |
|---|---|---|---|
| 0 | **M0 语言前置（运算符重载）** | 成员/非成员 `[]` `=` `()` `*` `->` `++` + `noexcept` + `static_cast` + 数组 new + placement new | ★ 全部**解析期拒收**；`double d = 1.5;` 也被词法拆错 |
| 1 | **M1 vector 自举** | 三指针布局 / 倍增扩容 / 迭代器=裸指针 | 依赖 L1 的 `sizeof` 才能与 clang 对拍 |
| 2 | **M2 list 自举** | 双向链节点 + 迭代器 `*`/`->`/`++` + 失效规则 | 等 M0 |
| 3 | **M3 iterator_traits + 算法解耦** | 偏特化 `T*` + tag dispatch | ★ 地基已通：`traits<T*>` 探针 rc=6（与 clang 同） |
| 4 | **M4 allocator + 生命周期** | placement new / 显式析构 / `rebind` | 与主线 L 的批 L4 复用；`new S[3]` 现在报错 |
| 5 | **M5 map / set / unordered_map 自举** | 红黑树不变式 / 哈希桶链地址 | `detail/rb_tree.h` 已写好（539 行），只差 minicc 编得过 |
| 6 | M6（可选） | `function` 的 SBO、`ranges` 视图惰性求值 | 需要可变参数模板 |

★ 每批交付三件套：`docs/learn/NN` + 单测/集成用例（**与 clang 对拍**）+ 突变验证脚本。

## N. 多继承虚表与 Itanium ABI 对齐（2026-12-07 实测，BUGS B80/B81/B82）

> 来源：用户在核对 `_ZTV` 布局时问「是不是 offset-to-top → class info → vtable entry」，
> 顺着这条线对拍 clang 查出三处偏差。**三条根因各自独立**，可分批修；
> 详细复现/证据/修法方向见 `docs/BUGS.md` 的 B80 / B81 / B82。
> 规范基准 = Itanium C++ ABI 2.5.2（clang 源码 `clang/lib/AST/VTableBuilder.cpp:1442` 逐字引用）。

| 序 | 批 | 一句话 | 现状（2026-12-07 实测，clang++-18 对拍） |
|---|---|---|---|
| 1 ✅ | **N1 主表补槽**（B80） | 覆写**次基类**虚函数 ⇒ 主表也要占一格（直接填本类实现），次表照旧填 thunk | `D : A, B` 的 `_ZTV1D` minicc 48 字节 / clang 56 字节；`E : D` 再覆写 ⇒ clang rc=231 / minicc rc=**200**（经 `D*` 的虚调用在主表搜不到槽，退化成直接调用） |
| 2 ✅ | **N2 次表随继承传递**（B81） | `E : D` 时把 D 的次表段（含各次基类）递归承接，`_ZTV1E` 要有自己的 B 段，构造期重装每根次 vptr | `B* pb = &e; pb->h()` ⇒ clang rc=231 / minicc rc=**200**；E 用隐式构造时 rc=**139 SIGSEGV**（叠加 B68） |
| 3 ✅ | **N3 空字段派生类的尺寸**（B82） | 「无字段 ⇒ totalSize = 8」的捷径要排除「有基类子对象」的派生类 | `struct D : A, B {}`（无字段）⇒ `Total size: 8 bytes` / clang `sizeof(D)`=**16** ⇒ 次 vptr 写到分配外 8 字节（运行 rc 碰巧对） |

★ 交付三件套同主线：`docs/learn/NN`（含 `_ZTV` 布局图与 clang 逐条对照）+ 单测/集成用例（双对拍 clang）+ 突变验证脚本。
★ 建议顺序 **N3 → N1 → N2**：N3 只动一行判据、N1 不动继承结构、N2 要动「基类承接 + 构造重装」两处，风险最高。

> ✅ **N1/N2/N3 已于 2026-12-08 全部完成**（BUGS.md B80/B81/B82 → fixed，docs/learn/73）。
> ctest 524 → 530；集成 197 → 200 份；突变 3/3 两侧红；`_ZTV1E` 与 clang 逐槽同序。

### N4. 对象布局与虚表组统一定稿（✅ 已完成 2026-12-08）

承接 B80/B81/B82。现有普通虚函数的主表槽序已按「主基类槽在前、本类新增槽在后」组织。待收口的是主表和次表的表示与定稿路径，以及基类和自身字段起点的硬编码对齐。

- [x] **Sema 一次定稿。** `processClassDecl` 收集已解析的直接基类、字段、按声明顺序排列的方法和覆写关系。由 `computeClassLayout` 先摆对象，再排虚表组。主基类放在对象 `+0` 并共享 `vptr`，多态类没有主基类时自己在 `+0` 留出 `vptr`。其余基类与字段按各自对齐摆放，记录最终大小和对齐，去掉基类摆放与自身字段起点的两处固定 `8` 字节对齐。
- [x] **主次表共用一套段和槽。** `ClassLayout` 只保留 `vtableSegments`，第 `0` 段为主表，其余为次表，全部使用段内 `entries`。移除独立的 `ClassLayout::vtableEntries` 和 `VTableEntry::index`。每段记录对象内 `vptr` 写入偏移、`_ZTV` 内表头偏移和地址点、`offset-to-top`。每个槽记录距地址点的字节偏移、目标方法及所需的 `this` 调整。布局日志同时显示槽相对地址点与 `_ZTV` 的偏移。
- [x] **保持 ABI 槽序。** 主表先继承主基类槽序，普通覆写原位换目标。本类新虚函数与只覆写次基类的函数按声明顺序连续追加。次表保留继承来的槽序。继承 thunk 时，按调用传入的子对象到目标方法所属子对象的偏移计算调整量，覆盖目标方法仍属于中间基类的情形。
- [x] **CodeGen 直接消费定稿结果。** 发射虚表与安装 `vptr` 都遍历同一份段数据。虚调用按调用视角取对应槽的字节偏移，例如 `B*` 调用使用 `B` 自身主表的槽偏移，运行时由对象的 `vptr` 找到实际表段。移除 CodeGen 的表头跨距推算和槽号乘指针宽度。Sema 校验 `vptr` 写入范围、地址点和槽序一致性。

**验收**

- 普通多继承 `X{int x}`、`Y{int y}`、`Z : X, Y { int z; }` 的偏移为 `0/4/8`，大小为 `12`，对齐为 `4`。补测主基类声明在第二位，以及本类多态但没有动态主基类的情形。
- `D : A, B` 的主表顺序为 `D::f、A::g、D::u、D::h、D::v`，主表和 `B` 次表地址点分别为 `_ZTV +16` 和 `_ZTV +72`。再把带次表的类放到非零偏移处，通过基类与派生类指针调用会读取字段的覆写方法，核对槽位和 `this` 调整。
- 用 Clang 的 x86-64 Linux 目标逐项对拍对象布局、虚表布局和运行结果。按项目规范交付学习文档、单测、集成回归和突变验证，突变至少覆盖强制 `8` 字节对齐、追加槽顺序改变和 `vptr` 地址点错误。

**本批范围**为普通虚函数和非虚继承。虚继承、构造期虚表、协变返回调整、虚析构成对槽位、EBO、基类尾部填充复用及 `sizeof` / `alignof` 语法另列。

**✅ 完成情况（2026-12-08，docs/learn/74 + BUGS.md B83/B84）**

| 验收项 | 实测 |
|---|---|
| `Z : X, Y {int z;}` 的偏移 / 大小 / 对齐 | `0 / 4 / 8`、12、4 —— 与 clang 一致 |
| `D : A, B` 主表槽序 | `D::f / A::g / D::u / D::h`，与 clang `_ZTV1D` 逐槽同序 |
| 主表地址点 / B 次表地址点 | `_ZTV+16` / `_ZTV+48`（4 槽主表），clang 同 |
| 带次表的类放在非零偏移处（`E : Y, D`） | rc=**3**（修前 88），与 clang 一致 |
| 交付 | 单测 `ClassLayoutFinalize.*` 9 例 + 集成 mi_17/mi_18 + 突变 5/5 两侧红 |
| 回归 | ctest 530 → **539**；集成 200 → **202** 份；基线 168 份日志 / 33 份汇编漂移，**rc 与运行输出 0 份变化** |

★ 顺带修掉两条同族缺陷：**B83**（thunk 调整量按段偏移取反，目标属于中间基类时静默错位）、
**B84**（基类摆放与字段起点两处硬编码 8 字节对齐）。

## O. 常量折叠与常量表达式（2026-12-07 实测）

★ **2026-12-10 进度**：第 1、2 条已修（BUGS.md B86 / docs/learn/76）——
`K<true + 1>` ⇒ 2、`K<'A' + 1>` ⇒ 66 与 clang 一致；第 3 条（折出字面量丢形态）同日完成。剩第 4、5、6、7、8 条。

起点是用户指着 `src/ast/constant_folder.cpp:99` 问「折叠能完整支持吗，`a + 1`、`foo()` 这些能解析出来么」。
实测四条链路，★ **前两条不在同一层**：补折叠引擎单独不生效 —— `K<true + 1>` 根本到不了折叠，
parser 在实参形态判定就把整条 `K<...>` 判失败了（试探回滚 ⇒ 按比较表达式解析 ⇒ 报未声明标识符）。

| 优先级 | 项 | 现状（实测） | 根因位置 | 理论点 |
|---|---|---|---|---|
| ~~★★★~~ ✅ | ~~**NTTP 实参的 char/bool 前瞻缺位**~~（2026-12-10 已完成，BUGS.md B86 / learn/76） | `K<true + 1>` / `K<'A' + 1>` ⇒ `use of undeclared identifier 'K'`（clang：合法，值为 2 / 66） | `parser.cpp` `parseTemplateArgumentList` 四支里只有 `-IntLiteral` 与 `IntLiteral` 带 `isExprContinuation` 前瞻，`KwTrue/KwFalse` 与 `CharLiteral` 两支没有 | [temp.arg.nontype] + [stmt.ambig] 试探回滚 |
| ~~★★☆~~ ✅ | ~~**折叠只认 `IntLiteral`**~~（2026-12-10 已完成，同上：`literalValue` 三种字面量并列） | `'A' + 1`、`true + 1` 不折（codegen 生成两条指令，运行值对） | `constant_folder.cpp:113-116` 的双 `IntLiteral` 判据 | [expr.const] |
| ~~★★☆~~ ✅ | ~~**折出字面量丢类型形态**~~（2026-12-10 已完成，BUGS.md B86 追加 / learn/76 v2） | `K<4L + 1>` 与 `K<5>` **合并成同一实例** `K<5:int>`；clang 视为不同类型（`void f(K<4L+1>); void f(K<5>);` 重载合法） | `constant_folder.cpp:124` 造 `IntLiteralExpr` 不传 `literalType` | [conv.prom] + usual arithmetic conversions |
| ★☆☆ | `foldNode` 的 `default` 不递归 | `foo(1 + 2)` 的实参内、`arr[1 + 1]` 的下标内都不折（纯少优化，运行值对） | `constant_folder.cpp:214-216` | 常量传播的递归面 |
| ★☆☆ | 无短路常量消除 | `0 && foo()` 不折 | `tryBinary` 要求两侧都已折成常量 | [expr.log.and] |
| ★☆☆ | NTTP 求值失败的诊断位置 | `K<1 / 0>` 报 `1:1`（借模板声明行，不是实参位置） | `TemplateArg` 无 `location` 字段 | 诊断定位 |
| ★☆☆ | 以 `<`/`>` 开头的比较实参 | `K<'a' < 'b'>` 退回「未声明标识符」 | `isExprContinuation` 刻意不含 `Less/Greater`（收尾 `>` 同 token） | [temp.names] |
| ☆☆☆ | 溢出与无符号回绕 | 一律 int64 试算，`INT64_MIN / -1` 不设防 | `tryBinary` 的纯 int64 试算 | [expr.const] UB |

**复现**（一条命令，无需 clang）：

```bash
printf 'template<int N> struct K{};\nint main(){ K<true + 1> a; return 0; }\n' > /tmp/k.cpp
./build/minicc /tmp/k.cpp -S -o /tmp/k.s    # ⇒ use of undeclared identifier 'K'
```

**已验证正常的形态**（不必再查）：`K<1 + 2>` ⇒ 3、`K<(1+2)*3>` ⇒ 9、`const int c=5; K<c*2>` ⇒ 10（常量传播命中）、
`K<'A'>` / `K<true>` 单字面量、`K<1 / 0>` 已有专用诊断（`non-type template argument is not a constant expression`）。

**受影响资产**（改动前需逐个复核，它们直接断言 AST 形态或报错文案）：
`tests/unit/test_expr_parser.cpp`、`test_template_deduction.cpp`、`tests/lang/test_basics_20/22/30`。

## 排期建议

0. **当前**（用户定向）：**主线 L 布局线 L1 → L4** 与 **主线 M STL 自举线 M0 → M5** 交错推进。先 L1（对齐与 `sizeof`/`alignof` —— 没有它，L2~L4 与 M1~M5 都没法与 clang 对拍），再 M0（运算符重载是 STL 的头号门槛）；模板线只剩 K-2/K-3
1. **近期**（1~2 轮）：A1 寄存器分配（后端从"学生作业"拉到"能用"）+ E1 随机差分 fuzz
2. **中期**：B1 运算符重载 → B1 lambda（.closure 转换是最值的理论点）+ C 组按 ★★ 收口
3. **远期**：深水区按需；D 组模板补全是"主线任务"血统，随时可插

## 完成记录

| 日期 | 完成项 |
|---|---|
| 2026-10-23 | 本文档建立；基线快照：362 单测 / 155 集成基线 / learn 01..47 |
| 2026-11-02 | 文档线收敛规则落地（constraints/06 §2.0 + 判据⑦ + 突变验证 30/30）；ROADMAP 重排为"第一屏给执行序"的三段式；基线快照：**396** 单测 / **165** 集成基线 / learn 01..**55** |
| 2026-11-02 | **文档标准一批**：按 `constraints/05`（族→技能归属 + 14 条冲突裁决）与 `constraints/06`（骨架规范）把全仓文档归族补骨架；新增 `check-doc-standard.sh`（6 条判据）+ `verify-doc-mutations.sh`（26 项突变验证）；`docs/arch/` 出首张架构图（archify）。基线快照刷新：376 单测 / 160 集成基线 / learn 01..50 |
| 2026-11-20 | 学习目标定向为"C++ 原理 + 布局原理" ⇒ ROADMAP 新增 **§0.2 主线 L**（四批 + 1 可选），模板线降为收尾；TODO 新增 `## L` 组。同日已完成 B60（嵌套类构造/析构身份，learn/62）；基线快照：**444** 单测 / **173** 集成基线 / learn 01..**62** |
| 2026-11-20 | 第二次定向：**还原 STL 主要数据结构 + 让 minicc 编得过 ministl** ⇒ ROADMAP 新增 **§0.3 主线 M**（M0~M6）；TODO 新增 `## M` 组；`operator[]`/`operator=`/`operator()`/`operator*`/`noexcept`/`static_cast`/`new S[3]`/placement new/浮点字面量 九项探针实测均拒收，`traits<T*>` 偏特化已通 |
| 2026-12-07 | **N1/N2/N3 完成**（多继承虚表三条 ABI 偏差，B80/B81/B82）：段模型独立成 `VTableSegment`、主表占槽判据收成 `!overriddenInPrimary`、段随继承整段承接、删除 `totalSize = 8` 捷径；ctest 524 → **530**、集成 197 → **200**；docs/learn/73 |
| 2026-12-08 | **N4 完成**（对象布局与虚表组统一定稿）：段为虚表唯一表示、槽改字节偏移、thunk 通用式、一次定稿、对齐模型与三条例行断言；连带修 B83/B84；ctest 530 → **539**、集成 200 → **202**；docs/learn/74 |
