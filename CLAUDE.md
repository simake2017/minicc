# minicc 项目记忆

## 项目定位（最高优先级）
本项目目的是**学习编译器理论**，不是造生产编译器。重点方向（★ 2026-11-20 用户定向扩充）：
① **C++ 模板机制**（实参推导≈合一算法、实例化≈结构化替换、两阶段查找、重载决议）；
② **C++ 原理 + 布局原理**（对齐/补齐、`sizeof`/`alignof`、EBO、[class.prop] 平凡性、
拷贝/移动语义、虚继承、对象生命周期）—— 见 ROADMAP §0.2 主线 L；
③ **STL 还原与自举**（还原 STL 主要数据结构，**让 minicc 编得过 ministl**）
—— 见 ROADMAP §0.3 主线 M。
一切设计决策以"可讲解、可观测"优先于"高性能、功能全"。

## 项目快照（已盘点，勿重复摸底）
- 管线：预处理器 → Lexer → Parser → SemanticAnalyzer → TemplateInstantiation → CodeGen（x86-64 AT&T .s）→ 自研链接器，约 18695 行 C++20，全阶段中文日志
- 已有：基础类型/auto/指针/左右值引用/const、类/public 继承/虚函数+vtable、new、类模板（仅显式实参）、if/while、字符串字面量、GCC 风格 mangling
- 缺口优先级：✅ P0 函数模板实参推导（S1~S6）✅ P0 预处理器（#include/#define/条件编译/pragma once）→ 下一项：**构造/析构** → 自动链接出可执行文件 → P2 for/break/continue、常量折叠、数组/enum/namespace
- 扩展点已定位：parseTemplateDecl 仅类模板分支（src/parser.cpp:264）；TemplateInstantiator 的 substituteType/clone* 引擎可复用于函数模板；符号表单符号需改候选集

## 交付三件套（每个子阶段必须全部产出，缺一不算完成）
1. **代码**：按固定顺序改动——README 语法表 → Ast/Parser → Sema → 新模块 → CodeGen → tests
2. **文档**：`docs/learn/NN-<主题>.md`，必含：理论背景（点名对应 C++ 标准章节如 [temp.deduct]、对应编译原理概念如合一算法）、设计决策、clang 源码对照表（文件:函数 → 本实现位置 → 简化了什么）、可复现实验命令、关键过程 ASCII 图
3. **测试**：`tests/test_tmpl_NN_*.cpp`（延续现有 01..10 编号），文件头注释写：预期行为、考察理论点；错误用例注明期望报错文案。回归红线：test_tmpl_01..10 永远全绿

★ **文档线收敛（2026-11-02）**：`docs/specs/` 与 `docs/designs/` **仅在接口/契约变更时才写**
——判据见 `docs/constraints/06-文档骨架规范.md` §2.0，由 `check-doc-standard.sh` 判据⑦机器检查
（每份 spec/design 必须声明一行「契约变更点」）。
纯特性实现 / 纯 bug 修复 / 纯重构 ⇒ **只出 `docs/learn/NN`**（学习产物），不补流程文档。
（业务规格仍按 biz-dev-pipeline 的 spec → design → 代码走；见 constraints/05 裁决 C1。）

## 开发规范
- 全阶段中文日志，关键算法要有 trace（如推导逐对打印 `P=T A=int ⇒ T := int ✓`）
- 语义 oracle：任何新特性先跑 `clang++-18 -emit-llvm -S` 确认预期，再写实现
- 参考源只移植算法、禁止整段拷贝 clang 代码；参照源码在 ~/cppproject/llvm-project/（即 /root/cppproject/llvm-project/）
- 工具链用本机 clang++-18；Makefile 的 macOS homebrew 路径是坏的要避开/修复
- **下一批做什么**：先读 `docs/ROADMAP.md` §0（当前优先级 = 执行序），别自己另起一条线

## 当前主线任务

★ **待办不在本文件** —— 统一到 `docs/ROADMAP.md` §0（当前优先级 = 执行序）。新会话接手：**先读 §0 再选活**。
★ **本文件只留"已完成"的台账**，且只留**最近 6 批的完整记录**（接手当前脉络要用的就是这几批）；★ **全量 58 批原文在 `docs/工作台账.md`**（每批的根因/修法/踩坑/边界都在那里，需要细节时读它）。
★ 下面的**历史索引表**一行一批，产物列指向 `docs/learn/NN` 与 `docs/BUGS.md` 的 B 编号 —— 按批号查详版，不必翻全文。

### 最近批次（完整记录）

✅ **多继承 this 调整量的单一来源已完成（BUGS.md B78，docs/learn/70）** ——
★ 起点是用户看 `_ZTV` 布局图时提的两句：「**这里好像没有把字段算进去**」（答：`_ZTV` 内部
偏移只由「表头 16 + 槽数×8」决定，字段在**对象坐标**里 —— 两个坐标系，这话是对的）
与「**而且外面已经算了 thunkAdjust 了**」—— 后半句戳中真问题。
① **病灶**：经 `B*` 调 `D` 覆写函数时 `this` 要加 `-16`，而这个量**三处各算一遍**：
Sema `entry.thunkAdjust = -(int)base.offset`（进标签名/日志）、CodeGen 次表头
`.quad -(int)base.offset`（运行时真读的那个）、`emitThunk` 运行期读 `vptr[-2]`；
★ 更糟的是 `emitThunk` 的**形参 `thunkAdjust` 只进 `emitComment`** —— 契约是装饰。
⇒ 两处一旦漂移，就是"标签说 16、实际加 -24"，**编译、链接、rc 全照旧**，只有运行值错。
② **修法**：唯一计算点 `BaseSubobject::offsetToTop`（`[relocate]` 里与 `sub.offset`
同一处产出 `= -(int)offset`）；Sema 覆写裁定与 CodeGen 次表头都读它；
`emitThunk` 改用形参发射 `addq $thunkAdjust, %rdi`（Itanium §2.4 的 non-virtual thunk：
调整量是**编译期常量**），去掉 `vptr[-2]` 访存（顺带少一次 load）。
③ **clang 对照**：`CodeGenFunction::EmitThunk`（CGVTables.cpp）/ `ApplyNonVirtualAndVirtualOffset`
（非虚偏移走常量、虚偏移读 vtable）/ `ASTRecordLayout::getBaseClassOffset`（偏移唯一权威）。
测试 tests/unit/test_thunk_adjust_single_source.cpp（`ThunkAdjust.*` **4 例**：
① thunk 不含 vptr 读取 ② 次表头值 == thunk 立即数（同源）③ 主表头为 0 ④ 单继承不发 thunk）
+ 集成正例 57（rc=**52**，双对拍 clang；★ 覆写函数**读字段** —— 只返回常量则 this 错位
看不出来，B68/learn/66 的同款教训）；
突变验证 **3/3** 两侧全红（`tools/verify-thunk-adjust-mutations.sh`：m1 符号取反 ⇒ 运行 46；
m2 计算点算错 ⇒ 101；**m3 表头与 thunk 脱钩 ⇒ 101** —— 编译链接全过，只有运行值变）。
全量 ctest 503 → **508**；集成 191 → **192** 份，既有基线 **4 份有意漂移**（thunk 体 2 行）
★ **rc 与运行输出逐字节不变**，已重刷基线；build 0 警告。
文档 docs/learn/70 + BUGS.md B78 + ROADMAP §0.1 批 0-20 ✅ + README 计数器。
★ **边界**：虚继承的 thunk（vbase 偏移是运行期量）未支持／协变返回的 thunk 未支持
（B65 同族）／offset-to-top 槽仍发射但已无 thunk 消费它（靠单测钉住它与 thunk 同源）。

✅ **相对限定名的命名空间链外溯已完成（BUGS.md B76，docs/learn/69）** ——
★ 起点是用户对着 `semantic_analyzer.cpp:786` 问的那句「**这个地方是 ns 不可见么**」
—— 核实：`lookupVisibleType` 只答**类型名**，而命名空间在符号表里**根本没有条目**
（`SymbolKind` 七类无 Namespace，命名空间只是 `m_currentNamespace` 字符串）⇒
「查不到」≠「不可见」，`:786` 的注释把两件事写在了一起。紧接着用户追问
「**比如 ns { class B{}, class D:: ns::B {} 这样不行？**」—— 实测这种写法**本来就能过**
（源码写法恰好等于登记名），真正失败的是另两张脸。
① **两张脸**：**(a) 继承域** `namespace a{namespace b{struct D : b::C{}}}` ⇒
clang rc=8 / 修前 `Base class 'b::C' not found`（`b` 是 `a` 的成员，外层可见）；
**(b) 表达式域** `outer` 内 `inner::Q::sv` ⇒ clang rc=25 / 修前 `Undefined variable`
（静态成员扁平键是 `outer::inner::Q::sv`，源码只写相对三段）。
② **判据**：新增 `canonicalQualifiedName(spelled)` 三步 —— ① `registeredClassName`
（类作用域可见名）② **命名空间链逐级外溯**（`m_currentNamespace` → 逐级去尾 → 空串；
★ B75 的第②步只拼当前整串，`a::b` 内写 `b::C` 会得到 `a::b::b::C`，正确答案
`a::b::C` 在**再外一层**）③ 都不中 ⇒ **原样**（诊断说用户写的名字，非法程序仍拒收）。
`canonicalBaseName` 退化成一行的薄封装 —— 判据只有一份，按域命名的入口只为可读。
③ **表达式域接入**：四个限定者使用点（`inferVar` 类内限定 / 符号表访问检查 /
`inferMember` / `inferCall` 限定分解）改调新入口；`inferVar` 的符号表查找改成
**先原拼写、查不到再按登记键查**一次（顺序反了会让全部既有基线多一行换算日志）。
④ **clang 对照**：`Sema::LookupUnqualified` / `LookupQualifiedName`（SemaLookup.cpp）
走 Scope 链；`Sema::ActOnIdExpression` 的 `CXXScopeSpec` 把限定名解析成 DeclContext
—— clang 天生没有"扁平键"，本仓的 `m_symbolTable["类::成员"]` 才需要补名字。
测试 tests/unit/test_qualified_name_ns_chain.cpp（`QualifiedNameNsChain.*` **6 例**，
★ ③ 断言"写全的写法**不产生**换算日志" —— 防有人把换算挪到 lookup 之前）
+ 集成正例 55（rc=**25**，两域合一，双对拍 clang）+ 负例 56（rc=1，
诊断仍含 `NoSuch::Q::sv`）；突变验证 **4/4** 两侧全红
（`tools/verify-base-class-canon-mutations.sh`；★ **m2 只拼当前整串 vs m4 整档退场**
两条都红 ⇒ 证明「当前档」与「外溯」各自承重）。
全量 ctest 495 → **503**；集成 189 → **191** 份（新增 2 份，其余**逐字节零漂移**）；build 0 警告。
文档 docs/learn/69 + BUGS.md B76（连带登记 **B77**：初始化列表不认限定构造名
`D() : ns::B() {}` / `D() : Outer::Inner() {}` ⇒ parser 报 `Expected '(' after member name`
—— 语法缺口，另立一批）+ ROADMAP §0.1 批 0-19 ✅ + README 计数器。
★ **边界**：using 指令 / inline namespace / 别名命名空间不参与外溯／`::ns::B` 前导
全局限定未支持／类模板名 `m_classTemplates` 的键口径未纳入／`obj.ns::m` 那种"命名空间
当成员限定者"仍走原路（非法程序）。

✅ **基类名的第三种口径已完成（BUGS.md B75，docs/learn/68）** ——
★ 起点是用户在核对 learn/67 的 `registeredClassName` 时，指着 `semantic_analyzer.cpp:1988`
问的那句「**这个地方的基类名字是裸名吗，因为下面注册的时候是全限定名**」—— 核实：
`ClassDecl::baseClassNames` 存的是**源码写法**（第三种口径，既非裸名也非登记名），
而下游**八个消费点**里七个按登记名读（`m_classTypes.find` 三 / 基类链 BFS 三 /
类图邻接表 / CodeGen RTTI），只有 `resolveCtorInitTarget` 用 `unqualifiedName(bn)` 兜住了裸名。
紧接着用户又追问「**还一种是 ns { class B{}; class D::B {}} 这种，是不是会有问题**」——
实测发现命名空间那两形态比嵌套类那种**更常见**，而且是同一根因的第二、第三张脸。
① **四张脸**（全部与 clang 对拍，修前全部 rc=1 `Base class 'X' not found`）：
类内相对 `Inner` vs `Outer::Inner`（clang 4）／命名空间内裸名 `B` vs `ns::B`（clang 5）／
跨层命名空间裸名 `X` vs `a::X`（clang 9）／命名空间内带段名 `inner::B` vs `outer::inner::B`（clang 7）。
② **换算单点 `canonicalBaseName(spelled)` 三步**：① `registeredClassName`（类作用域可见名，
命名空间链逐级外溯）② `m_currentNamespace + "::"` 前缀（★ **带段相对名的首段是命名空间不是类**，
①必然落空，只能由这步兜住 —— 两问各命中一步）③ 都不中 ⇒ **原样返回**（不是为了放行，
而是诊断要指向用户写的名字，且非法程序仍被拒收）。
③ **写回 AST** 而不是每个消费点各换一次（`processClassDecl` 继承循环里
`decl->baseClassNames[i] = canonicalBaseName(...)`）—— 八个点任一处"忘了换"就是静默断链，
这是 B73 的教训（同一判据两份实现，只有一份对）。
④ **clang 对照**：`Parser::ParseBaseClause` 只存 TypeSourceInfo，名字**在 Sema 解析**
（`Sema::ActOnBaseSpecifier` / `CheckBaseSpecifier`）；`Sema::LookupUnqualified` 走 Scope 链。
★ 值得记：**clang 的基类名从一开始就解析成声明指针**，根本不存在"名字口径"问题 ——
这是"用字符串名字表代替符号引用"的结构性代价。
测试 tests/unit/test_base_class_canon.cpp（`BaseClassCanon.*` **7 例**）+
集成正例 52（rc=**26**，四类形态合一个程序，双对拍 clang；其中 `base()` 的裸调用真走到了
基类链 BFS 这个消费点）+ 负例 53（类外裸名仍拒收）/ 54（诊断保留源码写法 `NoSuch`）；
突变验证 **3/3** 两侧全红（`tools/verify-base-class-canon-mutations.sh`）。
★ **m3 第一版不可观测**："查不到也硬拼名字"在全局作用域下拼出来的还是原样 ⇒ 两边都不红；
改成「去掉存在性守卫」+ 把观测点放在**诊断文案**（54）上才两侧全红。
全量 ctest 487 → **495**；集成 186 → **189** 份（新增 3 份，其余**逐字节零漂移**
—— ★ 既有 186 份里没有一份用相对基类名，说明这条缺口此前零覆盖）；build 0 警告。
文档 docs/learn/68 + BUGS.md B75 + ROADMAP §0.1 批 0-18 ✅ + README 计数器。
★ **边界**：基类名**没有独立 `location`**（锚类声明起点，53 是 27:1 / clang 27:12）／
不做 "did you mean"／`::ns::B` 前导全局限定未支持／基类合法性检查（`final`、重复基类、
不完整类型）全无 —— 同一族但另立一批／★ 别混判：`struct D : B {}`（B 有用户构造、D 没有）
修前 0 vs clang 1 是 **B68**，不是本条。

✅ **限定名的两种口径已完成（BUGS.md B73，docs/learn/67）** ——
★ 起点是用户核对 `registerFunction` 时连问三句：`semantic_analyzer.cpp:2641` 的
`m_functionMap[fullName]` **覆盖语义**（同名不同元数的重载只剩最后一个）、`:3838` 的
`m_currentClassName` 与 `qualifier` 是不是全限定名、以及「**这两个地方是应该改成
全限定还是不需要？**」—— 第三问把范围从"一处"扩成"整条链"，于是有了全仓
**10 个限定者使用点**的盘点。
① **盘点结论**：内核（`m_classDecls` / `m_classTypes` / `resolveQualifiedField` /
`findStaticDataMember` / `findMethodInHierarchy`）**统一吃登记名 —— 这个口径是对的**；
缺的是"源拼写 → 登记名"那一次翻译。而且只有 `inferCall` 换算过（**同一判据两份实现，
只有一份对**），`inferVar` 两处 + `inferMember` 一处全是裸用。
② **两条新坑（修的途中撞出）**：
**(a)** `lookupVisibleType` 只答**单段名**（"`C` 在这里可见吗"），而 `B::C` 要按
[basic.lookup.qual]/1 **逐段**解析，且嵌套表存的是**直接**嵌套类（`B::C` 的 `C`
不在 `A` 的嵌套表里）⇒ `registeredClassName` 写成 while 循环：首段走
`lookupVisibleType`、后续段走 `nestedClasses`；
**(b)** **限定调用从来没走过类方法表** —— 名字表的键是 `类::方法名`（`A::sm`），
同名不同元数的重载在这个键上**互相覆盖** ⇒ `A::sm(5)` 静默选中 `sm()`（clang 5 / minicc 2）。
修法是把限定名**分解**成"起点类（登记名）+ 裸成员名"，再接进成员判决的**第三个入口**。
③ **一处新判据**：非静态 + 类外 + 无对象 ⇒ 拒收
`call to non-static member function without an object argument`（clang 同文案同列号：
诊断锚点补到限定名**末段**）；类内/限定基类则补隐式 this（改写成 `this->f()`）。
★ 修前这条**编译通过、运行得 7**（把实参当 this）—— 与 B70 同族。
测试 tests/unit/test_qualified_name_canon.cpp（`QualifiedNameCanon.*` **8 例**，
④ 断言 **AST 形态**、⑦ 断言"起点类来自限定者"）+ 集成正例 49（rc=**44**，
双对拍 clang）+ 负例 50（位置 24:15 逐列一致）/ 51（嵌套类限定访问 private）；
突变验证 **4/4** 两侧全红（`tools/verify-qualified-name-canon-mutations.sh`）。
★ **两个测试盲区**：**(a)** m2 在**类内不可观测** —— 限定者恰为当前类时，限定入口与
裸调用入口结果相同，必须用「**限定基类**」（⑦）或「**类外**」（⑧）的形态才看得见；
**(b)** **负例头注释里的期望文案会被预处理器打进日志**（`[pp] [src-line] <SRC>…</SRC>`）
⇒ 突变脚本的 grep 必须只看 `^[ERROR]` 行（m4 第一次就是这么漏网的）。
全量 ctest 478 → **487**；集成 183 → **186** 份（新增 3 份，其余**逐字节零漂移**）；build 0 警告。
文档 docs/learn/67 + BUGS.md B73（连带登记 **B74**：自由函数重载的符号定名冲突
`symbol 'f' is already defined` —— 那是"符号怎么定名"，不是"名字怎么查"，另立一批）
+ ROADMAP §0.1 批 0-17 ✅ + README 计数器。
★ **边界**：类外静态成员的**类外定义**（`int Q::count = 0;`）限定者要从全局查、规则不同
（B60/B62 族，未改）／模板蓝图表 `m_classTemplates` 的键口径未纳入／访问诊断列号锚在
成员访问表达式（clang 锚成员名，差 7 列）／`using Base::f;` 仍不支持。

✅ **成员名字的作用域边界已完成（BUGS.md B70/B71/B72，docs/learn/66）** ——
★ 起点是用户核对 `registerFunction` 时连问两句：「**一个类有多个同名方法怎么办，
或者其他的类有重名方法**」→ 我盘了 `m_functionMap` 的键空间；紧接着用户指着
`semantic_analyzer.cpp:3948` 说「**这些地方不是直接使用了？**」—— 那一处正是我上一轮
断言"目前没有"的、**只经名字表不经重载决议**的路径，当场被打脸。
① **病灶收敛到一行**：`m_functionMap[decl->name] = decl;` —— 成员方法也占了**裸名键**。
七个读写点盘完（写 4：fullName / 裸名 / 内建 / 模板 mangled；读 4：inferVar / inferCall 的
初筛、兜底、ADL 判空），三条路同时中招：**B70** 类外裸调用成员方法 ⇒ **编译 rc=0、运行
SIGSEGV**（`this` 从未被传）；**B71** 类外裸用成员名 ⇒ 诊断退化到 `[LINK ERROR]`；
**B72** 类内裸调用**实参错位** ⇒ `f(2)` 得 1（clang 3）、派生类 `pf(4)` 得 0（clang 12）。
★ B72 是**修完 B70 才撞出来的**：路径改对了、符号也对了，但 CodeGen 看的是 callee 的
**形态**不是名字 —— `VarExpr` callee 按普通函数发（实参从 `%rdi` 起），被调方第一个
参数却是 `this` ⇒ 整体错位一个寄存器。无参方法看不出，所以潜伏至今。
② **三条修法**：**(a)** 键空间唯一标识声明（删裸名键；自由函数由 `fullName == name` 已覆盖，
成员只留 `类::方法`，模板实例用 mangled）；**(b)** `a.f()` 与类内裸调用**合并成一段判决**，
只差"搜索起点类"从对象类型来还是从 `m_currentClassName` 来（重载决议/成员模板/参数诊断/
访问检查共用一份，避免 B56 那种"另写一份随时间漂移"）；**(c)** 裸调用改写成
`this->f(...)`（语义上就是它），让 CodeGen 走成员访问的发射路径 —— **不在 CodeGen 里加特判**；
静态方法不改写（无 this）。
③ **clang 对照**：`Sema::LookupUnqualified`（类作用域找到即停）/ `DiagnoseEmptyLookup`
（文案逐字）/ `BuildCXXMemberCallExpr`（补隐式 this）/ `ActOnIdExpression`（直接造 MemberExpr）。
测试 tests/unit/test_member_name_scope.cpp（`MemberNameScope.*` **5 例**，②' 断言的是
**AST 形态** `callee->kind == Member` 而非汇编文本）+ 集成负例 46/47（rc=1，位置与文案双对拍）
+ 正例 48（rc=**23**）；突变验证 **3/3** 两侧全红（`tools/verify-member-name-scope-mutations.sh`；
★ m3 的集成侧证据是**运行** rc 23 → 10，编译 rc 照样 0）。
全量 ctest 471 → **478**；集成 180 → **183** 份（新增 3 份，其余**逐字节零漂移**）；build 0 警告。
★ **踩了一个坑**：`logdiff.sh` 用的是**根目录 `./minicc`**（= `./build.sh` 产物），
不是 `build-linux/minicc` —— 只 `cmake --build` 会留下旧二进制，基线存成旧结果
（表现为基线里出现一行 "Segmentation fault"）。**存基线前先跑 `./build.sh`**。
文档 docs/learn/66 + BUGS.md B70/B71/B72 + ROADMAP §0.1 批 0-16 ✅ + README 计数器。
★ **边界**：类内裸调用只查"当前类 + 基类链"（外层命名空间的隐藏规则未覆盖）／
`using Base::f;` 拉入的名字仍不支持／成员函数地址 `&A::f` 未支持／改写出的 `this` 恒为 `T*`（无 cv）。

✅ **限定名的答案来自名字表已完成（BUGS.md B79，docs/learn/71）** ——
★ 起点是用户看完 learn/69 后问的那句「**`semantic_analyzer.cpp:801` 这个方法里面对于
前面是 ns 的解析成全限定名了吗，怎么看着还是没有**」—— 实测：类与静态成员答得出，
命名空间限定的**自由函数 / 全局变量**答不出（`inner::helper()` / `inner::gv` 靠
`inferCall` / `inferVar` 各自的兜底扫描才勉强过 —— 同一问题三处实现）。用户给出方向：
「**参考 `parser.cpp:47` 这种方式，是不是可以所有的注册方式都能解析？**」
「**返回规范名，你那种属于不断打补丁的方式，很容易绕来绕去的犯错误**」。
① **判据搬进表**：`ParseScopeTable::canonical(spelled, startPath)` —— 名字解析的**答案**
（登记名）由表给，与 `classifyQualified`（答"它是什么"）共用 `lookupInPath`；
首段由内向外（[basic.lookup.unqual]/7）、后续段不外溢（[basic.lookup.qual]/1）、
末段必须在最终那层里**存在**（否则空串 ⇒ 调用方保留源码拼写）。
`canonicalQualifiedName` 退化成适配器（起点层 = 当前类 / 当前命名空间），
`registeredClassName` **整段删除** —— 两批补丁史（learn/68 的类作用域可见名、
learn/69 的命名空间链外溯）到此收成一份。
② **换表后 9 个既有单测立刻红** —— 它们 `Parser parser(...)`（自持 Sema）之后另起
`SemanticAnalyzer sema` 分析，表里一片空白 ⇒ 暴露第二个病灶：**作用域事实只活在
"解析它的那个 Sema"里**（driver 恰好一路用同一个 Sema 才对）。修法 `seedNameScopes`：
`analyze()` 开头从 **AST** 重灌"引入作用域的名字"（命名空间 / 类 / 嵌套类），
`openScope` 位并集 ⇒ 解析期登记过也不影响；答案只取决于 AST（clang 的 DeclContext 由
Sema 持久持有，正是同一个意思）。★ 放在 Pass 1 之前 —— 那时 AST 里还是裸名。
③ **沿途撞出一个真 bug**：切段按单个 `':'` 切，`"b::C"` 被切成 `["b","","C"]`，
中间空段当限定者 ⇒ 带段相对名全灭（`classifyQualified` 靠 `if (seg.empty()) continue;`
侥幸躲过，`canonical` 没有）⇒ 改成按**整对** `"::"` 切。
④ **clang 对照**：`LookupUnqualified` / `LookupQualifiedName`（SemaLookup.cpp）/
`CXXScopeSpec`（限定名 → `DeclContext*` 链）。★ clang 里"限定者是不是命名空间"不是
判断题（DeclContext 同形），本仓表里命名空间与类也同形（`NameInfo::scopePath`）⇒ 同一条规则。
测试 tests/unit/test_parse_scope.cpp 新增 `ParseScopeCanonical.*` **6 例**（双冒号切段 /
首段外溯 / 内层遮蔽 / 后续段不外溢 / 前导 `::` 只查全局 / 存在性守卫）+
tests/unit/test_canonical_scope_source.cpp（`CanonicalScopeSource.*` **3 例**：
命名空间限定的自由函数 / 全局变量 / 类内方法的起点层）+ 集成正例 58（rc=**22**，双对拍
clang）+ 负例 59（rc=1，诊断保留 `inner::NoSuch`，★ **m3 的集成观测点必须专门造**
"限定者存在、末段不存在"的形态 —— 旧负例 54/56 走不到造名那一步）。
突变验证 **4/4** 两侧全红（`tools/verify-base-class-canon-mutations.sh`
按新判据重写：m1 适配器恒等 / m2 首段不外溯 / m3 存在性守卫退场 / m4 切段退化）。
全量 ctest 508 → **518**；集成 192 → **194** 份，既有基线**只有两处措辞有意漂移**
（`（嵌套类的可见名 ≠ 登记名）` → `（可见名 ≠ 登记名）`，32 / 58 两例），其余**逐字节零漂移**；
build 0 警告。文档 docs/learn/71 + BUGS.md B79 + ROADMAP §0.1 批 0-21 ✅ + README 计数器。
★ **边界**：using 指令 / inline namespace / 别名命名空间不进表／类模板名键口径未纳入／
种子只灌"引入作用域的名字"（别名、枚举项、成员名不进表）／基类名仍无独立 `location`／
命名空间内写**裸名**调自由函数仍不可见 —— 那是 B37 的旧账，与本条无关。

### 历史批次索引（63 批 → 产物指针）

| # | 批次 | 产物 |
|---|---|---|
| 1 | 函数模板实参推导 S1~S6 已完成 | learn/01..06 |
| 2 | 预处理器 P0 已完成 | learn/07 |
| 3 | 主线 A 构造/析构与顶层声明已完成 | learn/08 ｜ tests×1 |
| 4 | 主线 B 自研链接器已完成 | learn/15 |
| 5 | 非类型模板参数 NTTP 已完成 | learn/18 |
| 6 | 类模板特化已完成 | learn/19 ｜ tests×1 |
| 7 | 主线 H decltype / SFINAE / 偏序裁决已完成 | learn/20 ｜ tests×1 |
| 8 | 「名字在哪一层当真」一批修复已完成 | learn/22 |
| 9 | ⑨ cv 限定符位置修正已完成 | learn/23 ｜ tests×1 |
| 10 | 类内类型别名已完成 | learn/24 ｜ tests×2 |
| 11 | 依赖类型名 `typename T::type` 已完成 | learn/25 ｜ tests×1 |
| 12 | ADL + 限定名查找已完成 | learn/26 ｜ tests×1 |
| 13 | 别名模板已完成 | learn/27 ｜ tests×1 |
| 14 | CTAD + 推导指引已完成 | learn/28 ｜ tests×1 |
| 15 | AST 分派重构已完成（五批次，全项目零 RTTI） | learn/29 ｜ tests×1 |
| 16 | 语言基础补齐 + 模板三项收尾已完成 | learn/31..34 |
| 17 | 带参成员方法符号回填（bug 修复，docs/BUGS.md B10） | B10 ｜ tests×2 |
| 18 | 多继承「成员住在哪个子对象里」一批修复已完成（BUGS.md B11~B15） | B11..B15 ｜ tests×1 |
| 19 | 模板模板实参的逐位签名匹配已完成 | learn/33 ｜ tests×1 |
| 20 | NTTP 类型域扩展已完成 | learn/35 ｜ B17 ｜ tests×1 |
| 21 | 类模板里的成员模板（bug 修复，docs/BUGS.md B18） | learn/34 ｜ B18 ｜ tests×1 |
| 22 | static/virtual 的识别位置（bug 修复，docs/BUGS.md B19） | learn/34 ｜ B19 |
| 23 | vtable 槽里的符号名与定义点不同源（bug 修复，docs/BUGS.md B20） | learn/17 ｜ B20 ｜ tests×4 |
| 24 | 「身份 = 名字 + 形参类型」四处落点收口（B22 + B20 缺陷 c） | learn/17 ｜ B22/B20 ｜ tests×1 |
| 25 | 实参绑定与名字可见性一批修复已完成（BUGS.md B21 / B24 / B25 / B26 / B27） | learn/36 ｜ B21/B24/B25/B26/B27 ｜ tests×1 |
| 26 | ministl::map（红黑树）已完成（STL 覆盖第 1 轮） | — |
| 27 | 内建静态宏 `__MINICC__` 已完成（飞轮第一块砖，docs/learn/37） | learn/37 ｜ tests×1 |
| 28 | 主线 C 首批（for / break / continue / 三元 ?:）已完成（docs/learn/38） | learn/38 |
| 29 | ministl::set + 红黑树分层抽取已完成（STL 覆盖第 2 轮） | tests×1 |
| 30 | 主线 D 首批（常量折叠 + NTTP 常量表达式实参）已完成（docs/learn/39） | learn/39 ｜ tests×1 |
| 31 | 主线 D 二批（constexpr + 常量传播 + 常量变量作 NTTP 实参）已完成（docs/learn/40） | learn/40 |
| 32 | 主线 C 二批（switch / case / default / do-while / 逗号表达式）已完成（docs/learn/41） | learn/41 |
| 33 | 主线 E 首批（原生数组与下标寻址）已完成（docs/learn/42） | learn/42 ｜ tests×1 |
| 34 | static 数据成员已完成（[class.static.data]，BUGS.md B33，docs/learn/44） | learn/44 ｜ B33 |
| 35 | 主线 I 第 2、3 项已完成（B32，docs/learn/45） | learn/45 ｜ B32 |
| 36 | 主线 I 第 1 项已完成（B31，docs/learn/46） | learn/46 ｜ B31 |
| 37 | const 类对象端到端修复已完成（BUGS.md B34） | B34 |
| 38 | 语句层 [stmt.ambig] 前瞻重写已完成（BUGS.md B35） | B35 |
| 39 | 两处剩余手写试探收口已完成（B36 批次，承接 B35） | B36/B35 |
| 40 | parser 阶段名字识别已完成（biz-dev-pipeline 流水线首例：spec → 设计 → 代码；docs/specs + docs/designs 为流程产物，learn/47 为学习产物） | learn/47 |
| 41 | 名字可见性裁决下沉 Sema（B37，docs/learn/48 + specs/designs 首例） | learn/48 ｜ B37 ｜ tests×1 |
| 42 | 作用域即身份（B38，Stage 2，docs/learn/49 + specs/designs） | learn/49 ｜ B38 ｜ tests×1 |
| 43 | 解析期活作用域表已落地（B39 + Stage 3 批 1，docs/learn/51 + specs/designs） | learn/51 ｜ B39 ｜ tests×1 |
| 44 | 源码注释对齐「四段式」标准已完成（docs/learn/50 + specs/comment-standard-conformance.spec.md） | learn/50 |
| 45 | 文档骨架标准一批已完成（主线 J，docs/constraints/05 + 06） | — |
| 46 | Stage 3 批 2+3（名字可见性：切活表 + C++20 UndeclaredTemplate 规则 + 登记表整类退场）已完成 （docs/learn/52 + learn/51 + specs/designs） | learn/52,51 ｜ B40 ｜ tests×2 |
| 47 | Stage 3 批 4（嵌套类）已完成（docs/learn/53 + specs/designs） | learn/53 |
| 48 | Stage 3 批 5（vtable 槽 → 声明句柄）已完成（docs/learn/54 + specs/designs） | learn/54 |
| 49 | ROADMAP 重排 + 文档线收敛规则已完成（docs/ROADMAP.md §0 + docs/learn/55） | learn/55 |
| 50 | 类模板里的嵌套类已完成（实例化步骤 5.8，BUGS.md B47，docs/learn/56） | learn/56 ｜ B47 ｜ tests×1 |
| 51 | 按值返回 + 拷贝省略已完成（BUGS.md B48/B49，docs/learn/57） | learn/57 ｜ B48/B49 ｜ tests×3 |
| 52 | 成员模板的形参表收口到自由模板那一份（BUGS.md B56，docs/learn/58） | learn/58 ｜ B56 ｜ tests×2 |
| 53 | 引用的别名语义（BUGS.md B6，docs/learn/59） | learn/59 ｜ B6/B58 ｜ tests×2 |
| 54 | 嵌套类的构造/析构身份 + 初始化列表构造目标（BUGS.md B60，docs/learn/62） | learn/62 ｜ B60/B61 ｜ tests×2 |
| 55 | 六个特殊成员补齐（拷贝/移动构造 + 拷贝/移动赋值，BUGS.md B66，docs/learn/63） | learn/63 ｜ B66 ｜ tests×2 |
| 56 | 访问控制（private/protected 的唯一判据落在使用点，BUGS.md B67，docs/learn/64） | learn/64 ｜ B67/B68 ｜ tests×4 |
| 57 | 构造函数身份收口（kind 唯一判据，判据搬到 parser，BUGS.md B69，docs/learn/65） | learn/65 ｜ B69 ｜ tests×2 |
| 58 | 成员名字的作用域边界（键空间 + 两个入口一段判决 + this-> 改写，BUGS.md B70/B71/B72，docs/learn/66） | learn/66 ｜ B70/B71/B72 ｜ tests×4 |
| 59 | 限定名的两种口径（换算单点 registeredClassName + 限定调用接方法表，BUGS.md B73，docs/learn/67） | learn/67 ｜ B73/B74 ｜ tests×5 |
| 60 | 基类名的第三种口径（源码写法 → 登记名，写回 AST；BUGS.md B75，docs/learn/68） | learn/68 ｜ B75 ｜ tests×5 |
| 61 | 相对限定名的命名空间链外溯（表达式域 + 继承域共用换算；BUGS.md B76，docs/learn/69） | learn/69 ｜ B76/B77 ｜ tests×4 |
| 62 | 多继承 this 调整量的单一来源（offsetToTop + thunk 立即数；BUGS.md B78，docs/learn/70） | learn/70 ｜ B78 ｜ tests×3 |
| 63 | 限定名的答案来自名字表（canonical 进表 + seedNameScopes；BUGS.md B79，docs/learn/71） | learn/71 ｜ B79 ｜ tests×4 |

### 交接状态

**未做（按优先级）**：★ **本文件不维护待办清单** —— 统一到 `docs/ROADMAP.md` §0（当前优先级 = 执行序）。
要点：§0.1 批 0（~~按值返回+拷贝省略~~ ✅ learn/57；~~实例化 5.8 克隆嵌套类~~ ✅ learn/56；
~~成员模板的形参表收口~~ ✅ learn/58；~~引用的别名语义（B6）~~ ✅ learn/59；
**批 0-3 = 全局类对象（B50）** = ★ 段错误，两根因：存储尺寸 + 全局取地址）→
★ 另有 **B57**（函数模板上的模板模板形参推导 + 默认实参填充，**自由与成员同款**）
+ **B58**（const / 右值引用形参按值传，实参可能是右值）
+ **B60/B61/B62/B63/B64**（2026-11-12 登记：类外定义限定者判据整条链 / 类模板静态成员类外定义 /
类体 static 成员解析日志空名 / Sema `stack@` 与 CodeGen 槽位不同源 / `const T&` 的两种表示
—— 见 ROADMAP §0.1 批 0-6~0-10；★ B59 已被同日的「模板限定表达式丢失多级链」占用，故顺延）
+ **B74**（自由函数重载的符号定名冲突 `symbol 'f' is already defined` —— 符号怎么定名，
不是名字怎么查；改 Itanium 式形参 mangling，会牵动 CodeGen/链接器/全部基线）→
**§0.2 主线 L 对象模型与布局**（★ 2026-11-20 用户定向："不只是模板，是 C++ 原理 + 布局原理"；
L1 对齐与 `sizeof`/`alignof` → L2 EBO + [class.prop] + 拷贝/移动语义 → L3 虚继承 →
L4 对象生命周期 → L5 可选 位域/union）→
**§0.3 主线 M STL 还原与自举**（★ 同日第二次定向："还原 STL 主要数据结构，从它们实际出发理解 STL 编译器"；★ **不是从零写 STL** —— ministl 已有 5826 行但跑在宿主 clang 上，M 线是**让 minicc 编得过它**，验收标准是**双栖**；M0 运算符重载是硬门槛（`operator[]`/`=`/`()`/`*`/`->`/`++` 今日实测全拒收）→ M1 vector → M2 list → M3 iterator_traits（`traits<T*>` 偏特化探针已通）→ M4 allocator → M5 map/set/unordered_map → M6 可选）→
§0.4 主线 K 模板线六项（别名模板特化的**非法程序拒收** / 偏特化模式的值位 /
`template<auto V>` 偏特化 / 模板模板形参的形参包·默认实参·嵌套 /
类外定义特化成员 / 函数模板显式 NTTP 实参）→ §0.5 降级区（语法面 17 条）→
§0.6 暂不开新战线。
**名字可见性三阶段（红线 1 改写后的路线，B37 起）**：Stage 1 = 可见性裁决下沉 Sema
✅（B37/learn/48）；Stage 2 = 作用域即身份 + 登记表退场一处 ✅（B38/learn/49）；
Stage 3 = **批 1** 活表就位（行为不变）+ **批 2+3**（✅，见上条：value 位落地 /
C++20 `UndeclaredTemplate` 规则 / 三处消歧点切活表 / `NameRegistry` 整类退场）
+ **批 4 嵌套类** ✅（见上条：类作用域链 + 登记名带作用域 + 查找顺序由内向外 +
构造函数符号回填；docs/learn/53）+ **批 5 虚表槽句柄化** ✅（见上条：槽挂声明 +
符号唯一定名点；docs/learn/54）；
★ 三阶段走完后，Parser 侧**不再有任何自建的名字/作用域事实**，
剩下的是"作用域链能表达的东西"（类作用域成员 / using 声明 / 嵌套类已在批 4 完成）；
**B37 查实、到 Stage 3 批 5 仍未修的一处缺口**：命名空间变量在块作用域不可见
（`namespace N { int g; }` 裸用 g 不可见）。
⏭ 后续计划见 **docs/ROADMAP.md §0**（★ 2026-11-02 起改为"第一屏给执行序"的三段式：
§0 当前优先级 → §1 下一条主线 → §2 既有主线存档）。新会话接手：**先读 §0 再选活**。
★ 文档**内容侧**欠账（骨架已齐、内容待补）：lines 扩到 10 条 / business「观测点」节
与实际日志键对齐 / learn 的「真实版多做了什么」落到函数级 / arch 再加 2~3 张
—— 见 TODO.md G 组。

**完整提示词与子阶段定义：docs/prompt-template-deduction.md**——新会话接手时先读它。

**完整提示词与子阶段定义：docs/prompt-template-deduction.md**——新会话接手时先读它。
