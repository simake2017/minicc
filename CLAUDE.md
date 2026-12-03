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

✅ **构造函数身份收口已完成（BUGS.md B69，docs/learn/65）** ——
★ 起点是用户指着 `semantic_analyzer.cpp:2221` 问的那句「**parser 的时候并没有设置
这个 kind 是构造吧？**」—— 核实：kind **不归 parser 管**，它写在 `ConstructorDecl()`
的构造函数里（`include/ast.h:707`），全仓**七处造点**（parser 2 / 合成 3 / 克隆 2）类型全对。
再往下问"那 `name == ownName` 兜底是不是死的"，两条实测合起来才定案：
① 只留 kind ⇒ ctest 全绿 + 179 份日志**逐字节零漂移**（合法路径上它确实不承重）；
② 但 `struct T { int T(); };`（clang 拒收 `constructor cannot have a return type`）
从 rc=1 变 **rc=0 静默通过** ⇒ 那句兜底**不是多余，是唯一在拦非法形态的东西**，
只是拦在链接期（`[LINK ERROR] T::T 未定义`）。
⇒ 修法不是删兜底，而是**把判据搬到能看见返回类型的那一层**：
`parseFunctionDecl` 在「返回类型已吃下 + 名字 == 类裸名」时报 clang 原文案
（合法构造 `A() {}` 走 `parseConstructorDecl`，到不了这里）；兜底随之自然退场。
测试 tests/unit/test_ctor_return_type.cpp（`CtorDecl.*` 3 例：拒收 / 不误伤 /
★ 合成判据只看 kind —— 数**默认构造**而非全部构造，拷贝/移动构造也是 `ConstructorDecl`）
+ 集成负例 45（rc=1，21:9 与文案双对拍 clang）；突变验证 **2/2** 两侧全红
（`tools/verify-ctor-decl-mutations.sh`；★ 集成侧不能只看 rc —— m1 下负例 rc 仍是 1，
只是变成链接期失败，必须断言诊断含 `[Parse Error]` 与那句文案）。
全量 ctest 467 → **471**；集成 179 → **180** 份（新增 1 份，其余**逐字节零漂移**）；build 0 警告。
文档 docs/learn/65 + BUGS.md B69（open → fixed）+ ROADMAP §0.1 批 0-15 ✅ + README 计数器。

✅ **访问控制已完成（BUGS.md B67，docs/learn/64）** ——
★ 起点是用户指着 `semantic_analyzer.cpp:2166` 问的那句「**这个地方不需要考虑是不是 public 么**」
—— 顺着查下去：**不是那一处漏了，而是全仓没有一处读 `AccessModifier`**。
① **病灶**：`class A{int v; public: A(){v=1;}}; int main(){ A a; return a.v; }` ⇒ clang rc=1
`'v' is a private member of 'A'` / 修前 minicc **rc=0 静默通过**（运行 rc=1）。
`class` 默认 private 是 parser 自己就写着的事实（`currentAccess = Private`）⇒ 影响面是
**每个没写 `public:` 的 class 成员**。三层同时缺：**采集**（`StaticDataMember` / `FunctionDecl`
都没有 access 字段，`parseMethodDecl` 的形参名还被注释成 `AccessModifier /*access*/`）+
**判据**（全仓 `AccessModifier` 只写不读）+ **使用点**（查到就用）。
② **判据单点** `checkMemberAccess(declClass, declAccess, member, loc)`：public / 同类 /
嵌套类前缀（C++11 [class.access.nest]/1）/ protected + 派生 四条放行，其余报 clang 原文案；
报错只点**裸名**（`A::sm` ⇒ `'sm'`），限定者由 "member of 'A'" 表达。
③ **使用点八处**：`inferMember` 五（type-access 静态 / 限定名 / 裸字段 / 对象取 static / 成员方法）
+ `inferCall` 二（重载冠军 / `m_functionMap` 扁平键）+ `inferVar` 一（类外限定名）。
★ **后两处是实测抓出来的**：补完前六处后 `A::s` 与 `A::sm()` **仍然放行** ——
静态成员在全局符号表里是**扁平键**（`A::s`），名字解析根本不经过类作用域。
④ **static 的 access 从声明表查**：`findStaticDataMember`（沿基类链查
`ClassDecl::staticDataMembers`），`Symbol` **故意不加** access ——
**符号表管存在，声明表管可见性**；定义登记不看 access（clang 同款：成员挂进 DeclContext 不判）。
⑤ **模板克隆随声明带 access**（`cloneMethod` + 两处 static 克隆），否则 `Box<int>` 的成员全退回 public。
⑥ **clang 对照**：`SemaAccess::CheckAccess`（clang/lib/Sema/SemaAccess.cpp）由**使用点**调用；
`BuildMemberReferenceExpr` / `LookupQualifiedName` 决议之后才判。
测试 tests/unit/test_access_control.cpp（`AccessControl.*` **10 例**，含"定义登记不看 access"与
"模板实例仍拦"两例）+ 集成正例 40（7 检查点，与 clang 对拍 rc=0）+ 负例 41/42/43/44（rc=1，文案逐字同 clang）；
突变验证 **9/9** 实跑变红（`tools/verify-access-control-mutations.sh`，单测侧与集成侧**两侧全红**）。
全量 ctest 453 → **467**；集成 174 → **179** 份（新增 5 份，其余 **逐字节零漂移**）；build 0 警告。
★ **m9 的集成侧一度漏网**：前三个负例都不碰模板实例 ⇒「克隆不带 access」只在单测侧变红。
补负例 `test_basics_44_access_control_template_error.cpp`（`Box<int> b; b.priv()`，rc=1，双 clang 对拍）
后才两侧全红 —— **每一处判据都要问一句「集成侧有能观测到它的程序吗」**。
文档 docs/learn/64 + BUGS.md B67 + ROADMAP §0.1 批 0-13 ✅（连带登记 **B68** + 批 0-14）+ README 计数器。
★ **边界**：friend 未支持／`private`/`protected` **继承** parser 仍拒收／protected 的
"必须经派生类对象"未做（[class.protected]/1 后半句）／构造析构的访问未检查／
类内**裸名**访问走 `inferVar` 名字查找，不拦"派生类裸名取基类 private"。
★ **顺带撞出**：**B68** —— `struct B{int p; B(){p=5;} int getp(){return p;}}; struct D:B{}; D d; d.getp()`
⇒ clang 5 / minicc **0**（合成 `D::D()` 只建子对象、**不调 `B::B()`**，静默算错）。
撞见过程：本批集成用例最初用「基类 protected **字段**」当载体 ⇒ minicc 跑 0、clang 跑 5。
★ 写测试能撞出无关的静默缺陷，这是最近三批里第二次（B66 也是这么撞出来的）。

✅ **六个特殊成员补齐：默认生成拷贝/移动构造与拷贝/移动赋值（BUGS.md B66，docs/learn/63）** ——
★ 起点是用户问的那句「**是不是没有默认构造/拷贝构造/拷贝赋值/移动构造/移动赋值/析构这个规则**」
—— 实测确认：**六个里只做了两个**（默认构造 + 析构），中间四个既没有声明也没有调用点。
① **病灶**：`isTrivialCopy` / `isClassAssign` 两个标志位**无条件**置位 ⇒
`struct S{int v; S(){v=1;} S(const S& o){v=o.v+100;}}; S a; S b = a;` ⇒
clang rc=**101** / 修前 minicc rc=**1**（用户拷贝构造**从未被调用**，静默算错）。
★ 日志还写着"平凡拷贝（**无用户拷贝构造**）"—— 判据根本没看。
② **判据单点**：`isTriviallyCopyable`（[class.prop]/1 简化版）：用户声明了析构或任一特殊成员、
或任一成员/基类不可平凡复制 ⇒ 不可平凡复制。**平凡 ⇒ 就地逐字节（零漂移）；
不平凡 ⇒ 回填符号 + 发真实调用**。
③ **身份落在声明上**：`FunctionDecl::specialKind`（拷贝/移动构造名字相同、参数个数相同；
拷贝/移动赋值连名字都同为 `operator=`）⇒ 用户手写的也**按首形参形态打同一个标**
（[class.copy.ctor]/1,5），`findSpecialMember` 只认标记（突变 m6：去掉打标 ⇒ 三例同时红）。
④ **CodeGen 逐成员展开**：合成函数 body 是空块，`emitDefaultedSpecialMember` 按对象布局
遍历 —— 类成员 `callq` 它的拷贝构造、标量 `rep movsb`（[class.copy.ctor]/9）；
`_vptr` 不参与（字段从偏移 8 起，构造分支负责装）。
⑤ **clang 对照**：`Sema::AddImplicitlyDeclaredMembers`（SemaDeclCXX.cpp:14027）逐个
Declare；平凡性 `Type::isTriviallyCopyableType`；发射 `CGClass.cpp:EmitCopyOrMoveConstructor`。
测试 tests/unit/test_special_members.cpp（`SpecialMembers.*` 9 例，断言性质：合成齐四个 /
用户版本不重复合成 / 拷贝与移动符号不同 / 不平凡 ⇒ callq / 平凡 ⇒ 就地 movsb / 类成员递归 /
赋值走 operator= / vptr 不参与）+ 集成 tests/lang/test_basics_40_special_members.cpp
（12 检查点，与 clang 对拍 rc=0）；突变验证 **6/6** 单测实跑变红、5/6 集成侧同样红
（m5 集成侧不可观测：合成的拷贝赋值本身逐字节，只能由汇编断言钉住）。
全量 ctest 444 → **453**；集成 **174** 份（新增 1 份、**112 份有意漂移** —— 每类多 4 个
合成函数体 + 若干 `[special]` / `[sema:self]` 日志行；★ **rc 与运行输出逐字节不变**，
已重刷基线）；build 0 警告。
文档 docs/learn/63 + BUGS.md B66 + ROADMAP §0.2 L2（标"第一步完成"）+ README 计数器。
★ **边界**：移动构造/移动赋值的**调用点不可达**（`T b = T(x);` 与 `T b = f();` 都走
拷贝省略，`b = T();` 的空实参构造表达式尚未识别）／用户手写 `operator=` 要 M0 运算符重载／
模板实例类不合成（实例化不经 `processClassDecl`）／**合成的默认构造与析构仍不递归成员**
（那是六大里第 1、6 项自己的缺口，`struct Inner{Inner(){v=5;}}; struct Outer{Inner m;};`
⇒ 0 vs clang 5）。

✅ **嵌套类的构造/析构身份 + 初始化列表构造目标已完成（BUGS.md B60，docs/learn/62）** ——
★ 起点是用户点单的一句观察：「`semantic_analyzer.cpp:2060` 这里的 `decl->name`
**有可能是 `A::B::className` 了**」—— 核实后确认：**那两行名字比较是死分支**
（`kind` 判据兜住了，改它观测不到任何行为变化），但紧跟其后的**合成**用登记名当函数名，
而初始化列表的构造符号 CodeGen **又拼一遍** ⇒ 合法程序汇编期就炸。
① **病灶**：`struct Outer{struct Inner{int v; Inner(int x){v=x;}}; Inner m; Outer():m(9){}};`
⇒ clang rc=**9** / 修前 minicc **`as` 报 `junk '::Inner_Outer::Inner_1'`**（rc=1）；
合成 ctor 名 = 登记名 ⇒ `Outer::Mem_int_Outer::Mem_int`，与用户写的 `Outer::Inner_Inner`
**两种符号口径**。★ 这是 B42（构造符号 CodeGen 硬拼）漏改的第三条路径。
② **判据单点**：`unqualifiedName`（`src/ast/type.h`）—— 构造函数的名字是**本类裸名**
（[class.ctor]/1 的注入类名），限定前缀只是**作用域身份**（learn/49）。
合成 ctor/dtor、实例化改名（`template_instantiation.cpp` 拿 `blueprintName` 比裸名恒为假）、
CodeGen 兜底拼符号 —— 全部走它。
③ **Sema 回填**：`CtorInitializer::{isBaseInit, ctorSymbol}`；
`resolveCtorInitTarget`（Pass 1 的"成员是否存在"校验与 Pass 3 的回填**共用一份答案**）
+ `pickBestByArgs`（与 `T x(args)` 同一套决议）⇒ CodeGen 只发符号。
④ **连带的静默缺陷**：合成 ctor 名变裸名后，`registerFunction` 把成员按**裸名** define
进全局符号表 ⇒ `namespace N { struct S { int x; }; } int main() { S; }`（clang 拒收
`use of undeclared identifier 'S'`）**静默通过** —— 既有单测
`NameVisibility.NamespaceTypeNotVisibleAtGlobalScope` 当场抓住。修法：**只登记自由函数**
（[basic.lookup.unqual]/6）。★ 反方向也踩过：改成"用限定名登记" ⇒ 占用静态成员的
`类名::成员名` 键空间 ⇒ `d.g()` 被误判成 static member（单测钉住）。
⑤ **clang 对照**：合成默认构造用 `Context.DeclarationNames.getCXXConstructorName(ClassType)`
（SemaDeclCXX.cpp:14356）；`Sema::BuildMemInitializer`（:4431）/ `Sema::BuildCXXConstructExpr`
（:16431）选目标，CodeGen 的 `EmitCXXConstructExpr`（CGExprCXX.cpp:612）只读声明。
测试 tests/unit/test_nested_class_ctor_identity.cpp（`NestedCtorIdentity.*` 8 例：裸名口径 /
符号唯一 / 不重复合成 / 回填 / 基类目标 / 缺失目标拒收 / 成员名不泄漏 / 不误判 static）
+ 集成 tests/lang/test_basics_39_nested_class_ctor.cpp（7 检查点，与 clang 对拍 rc=0）；
突变验证 **10/10** 实跑变红（`tools/verify-nested-ctor-mutations.sh`，5 条判据 × 单测/集成两侧）。
ctest 436 → **444**；集成 **106 份有意漂移**（合成 ctor/dtor 名字 + 成员函数退出全局符号表；
★ **rc 与运行输出逐字节不变**，已重刷基线）；build 0 警告。
文档 docs/learn/62（新）+ BUGS.md B60（连带登记 **B61**：`m_classLocals` 平表，
不同块同名类对象串栈偏移）+ ROADMAP §0.1 批 0-11 标 ✅ + README 计数器（444 / 173 / learn 01..62）。
★ **边界**：`p->v`（指针取**字段**）仍是既有缺口（B50 同族；本批集成用例改用成员方法读值）／
`m_classLocals` 平表（**B61**）／嵌套类作基类（B43 遗留）／委托构造与 NSDMI 未支持。



### 历史批次索引（59 批 → 产物指针）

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
