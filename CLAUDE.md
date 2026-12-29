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
- 已有：基础类型/auto/指针/左右值引用/const、类/public 继承/虚函数+vtable、new、类模板（仅显式实参）、if/while、字符串字面量、GCC 风格 mangling、运算符重载（M0：成员 `[]`/`=`/`()`/`*`/前缀 `++`、非成员 `<`，learn/87）
- 缺口优先级：✅ P0 函数模板实参推导（S1~S6）✅ P0 预处理器 ✅ M0 运算符重载（learn/87）→ 下一项：**按 docs/ROADMAP.md §0 执行序**（主线 L1 `sizeof`/`alignof` 与主线 M1 vector）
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
★ **本文件只留"已完成"的台账**，且只留**最近 6 批的完整记录**（接手当前脉络要用的就是这几批）；★ **已迁移的历史批次原文在 `docs/工作台账.md`**（每批的根因/修法/踩坑/边界都在那里，需要细节时读它）。
★ 下面的**历史索引表**一行一批，产物列指向 `docs/learn/NN` 与 `docs/BUGS.md` 的 B 编号 —— 按批号查详版，不必翻全文。

### 最近批次（完整记录）

✅ **模板形参可见性收进解析期作用域表已完成（BUGS.md B98，docs/learn/88）** ——
★ 起点是用户指着 `parser.cpp:174` 问「**这里还要专门形成一个 templateParam 的链吗，
如果使用之前的作用域链不行么？**」——核实：`TemplateParamFrame` 与
`ParseScopeTable` 的 `TemplateParam` 层在同一处进出（`:1492` / `:1862`），
形参名早已登记进作用域表（`:1440`），只有"是哪一位形参"仍靠第二套栈。
① **表补负载**：`NameInfo` 加 `const TemplateParam* param`；`declare(name,bits,param)`
同条写入；新增 `ParseScopeTable::lookupTemplateParam` 沿同一作用域链内→外首命中，
命中普通声明即返回空（遮蔽规则与 `classify` 一致）；
② **Parser 收口**：`TemplateParamFrame`/`m_currentFrame` 整块删除，
`parseTemplateParameterList` 不再收 frame，`lookupTemplateParam` 转调
`Sema::lookupParseTemplateParam`；登记处传 `&tp`（形参由 shared_ptr 拥有、指针稳定）；
③ **两阶段**：先等价迁移（跳过无负载条目）确认 ctest 637/637 + 集成 226 份零漂移，
再收紧首命中遮蔽并加单测。
测试 `ParseScopeTemplateParam.*` **4 例** + 突变
`tools/verify-template-param-scope-mutations.py` **3/3 单测侧全红**；
全量 ctest 631 → **638/638**；集成 226 份逐字节零漂移（阶段二收紧形态此前无集成覆盖）。
★ **边界**：`shadowing template parameter` 诊断未做／形参层深与位置身份未建／
`Box<T>::Inner<U>` 嵌套模板成员实参替换缺口不在本条。

✅ **字面量形态判定收口到 `LiteralReader` 已完成（commit 7556938，docs/learn/86）** ——
`parseValueArgument()` 原先按 token 跨度逐 token `static_cast` 判裸字面量；新增
`LiteralReader`（`tryRead` / `classifyAst` / `classifyWritten` / `decodeChar`）
统一回答「字面量长什么样」，`TemplateArgumentParser` 只保留 `ofValue` / `valueExpr`
分流与日志策略；裸整型/布尔/字符/负整型形态与旧日志逐字节不变。

✅ **M0 运算符重载已完成（BUGS.md B97，docs/learn/87）** ——
★ 起点：主线 M 硬门槛（没有 `operator[]`，vector 连接口都声明不出来）。① **Parser/词法**：
`parseOperatorName` 规范化 `operator[]/()/+=...`、`looksLikeFunctionDeclarator` 认运算符声明、
非成员 `operator[]/()/=` 按 clang 文案拒收；`++` 词法 + 前缀 `UnaryOp::PreInc`。
② **Sema**：保留原运算 AST 节点 + `operatorCall` 合成 `CallExpr`；成员候选（类层次 BFS、
派生同名隐藏基类）与非成员候选统一进 `selectOperatorCandidate`（引用绑定 + 精确/转换 rank、
并列报 clang 式歧义）；覆盖成员 `[]`/`=`/`()`/`*`/前缀 `++` 与非成员 `<`；
用户 `operator=` 打 `CopyAssign/MoveAssign` 特别成员标防重复合成。
③ **CodeGen/符号**：`operatorSafeName` 避免 `operator+`/`<` 净化撞标签（`operator=` 保持旧拼写零漂移）；
CodeGen 消费 `operatorCall`，引用返回交地址 + 值语境 `emitValueExpr` 加载（顺带修正
`test_tmpl_15` run-rc 为与 clang 一致的 0，属有意漂移）。
测试：单测 `test_operator_overload.cpp` **11 例** + 集成正例 test_basics_71（rc=**127**，
双对拍 clang）+ 错误用例 test_basics_72/73/74；突变 `tools/verify-operator-overload-mutations.py`
**3/3 两侧全红**；全量 ctest **631/631**；集成 **226 份逐字节零差异**（新增 4 份含 learn/86 后基线）。
★ **边界**：仅 M0 六类；`operator->`/new/delete/转换运算符/后缀 `++`/复合赋值、重写候选、
模板运算符函数与 ref-qualifier 未做。

✅ **Parser 协作者收口 + 模板默认实参表达式 + 数组 type-id 已完成（BUGS.md B96，docs/learn/85）** ——
★ 起点是用户带 `parser.cpp:242 / 613 / 1152 / 1179` 四处来问「判定是不是表达式/类型
要不散落手写、统一封装、整体面向对象一点」。① **五个协作者**：`ParseProbe`
（`tryParse` 成功提交 / `lookahead` 永远回卷；迁移函数声明符前瞻时误用 tryParse
⇒ 成功提交游标停在 `(` 报 `Expected type name`，已修）、`NameClassifier`、
`LiteralReader`、`TypeIdParser`（`parseTypeId()` + `parseArraySuffix`）、
`TemplateArgumentParser`（`parseArgument` / `parseValueArgument` / `parseDefault(kind)`）。
② **模板实参**：值实参统一交 `ExpressionParser`，按消费后 token 跨度+AST 认裸字面量
保留旧 `ofValue` 形态/日志；比较表达式 `K<true < false>` / `L<'a' < 'b'>` 可过；
裸 `Buf<4>` 与纯值名短路日志逐字节不变。③ **默认实参**：Parser 按
`TemplateParamKind` 分流（Type→type-id / NonType→值表达式 / Template→模板名）；
Sema 新增 `foldValueArgument` 与 `materializeDefaultArgument`（依赖表达式经
`substituteExpr(..., preserveValueTypes=true)` 替换后折叠、auto 反推/窄化/形态归一），
类模板与别名模板共用；`cloneExpr` 加 preserveValueTypes 开关避免既有基线漂移。
④ **数组 type-id**：`using`/`typedef`/模板实参/形参/默认类型实参接 `TypeIdParser`。
⑤ Driver Phase 4 跳过多位全 NTTP 模板的固定演示实参。
测试 `test_parser_collaborators.cpp` **14 例** + 集成正例 tmpl_89（rc=**255**，双对拍
clang）+ 负例 tmpl_90（rc=1 解析拒收）/ tmpl_91（rc=1 非恒定默认值）；
全量 ctest **602 → 619/619**；集成基线 219 → **222**，**既有 219 份逐字节零漂移**。
★ **边界**：完整 declarator（返回数组/数组引用）／非整型 NTTP 默认表达式／模板模板
默认仅模板名链／别名模板显式表达式实参仍走旧延迟折叠（test_tmpl_76 基线不动）/
默认实参缓存键仍按显式实参列表计算。


✅ **Parser 名字角色谓词收口 + 模板实参纯值名短路已完成（BUGS.md B95，docs/learn/84）** ——
★ 起点是用户指着 `parser.cpp:680` 问「**解析 type 没有判断是不是 var**」，随后提议
「**封装成一个检测是不是类型或者 var 的函数，多处统一调用**」。① **谓词收口**
（commit `40cfd3d`，行为零漂移）：新增 `isDeclaredName` / `isTemplateName` /
`isValueName` 三个薄谓词委托 `nameBits()`（Sema 活作用域表），替换
`isTemplateNameHere`、`isTemplateNameInTemplateId`、裸名声明候选（原 `:1926`）
三处手写 `ScopeBit` 位测试；未压成「类型还是 var」布尔（位可叠加：`Value|Template`
是函数模板、`Type|Template` 是类模板）。② **纯值名短路**：新增
`isValueOnlyName`（`nameBits == ScopeBit::Value`），`parseTemplateArgumentList`
的 else 分支在 type-id 试探前判「`Identifier` + 后非 `::` + 非当前模板形参 +
纯值名」⇒ 直接调用常量表达式实参解析（`parseConstExprArg` lambda）；`Box<a>` 从「parser 记 `(type) a`、
Sema 用常量表重解」变为「parser 记 `(value) <constant expression>`、Sema 折叠
`valueExpr`」（`[fold]` + `常量表达式实参求值`）。③ **不短路**：依赖形参
`Buf<N>`（`containsTemplateParam`/替换引擎认 Type 节点）、`Value|Template` 模板名、
限定名、未知名字 —— Sema 侧 `lookupConstValue` 重解保留为兜底。
④ **clang 对照**：`ParseTemplateArgument`（isCXXTypeId → 表达式兜底）/
`Sema::ClassifyName` / `isTypeName`。
测试 `TemplateArgExpression.*` 7 例（旧契约单测 `BareNameStaysTypeArgThenResolvedBySema`
改名 `BareValueNameBecomesValueArg`，断言 `(value)` 与 `⇒ 5`）；全量 ctest **602/602**；
`./build.sh && ./logdiff.sh diff` 通过；集成 219 份中仅 `test_tmpl_76_nttp_const_var`
一份日志有意漂移（rc / 汇编 / 运行输出不变），已刷新基线。★ 第一次接入短路时旧单测
立刻红 ⇒ 证明契约被钉住，用户确认按方案 A 改契约。
★ **边界**：依赖模板形参仍走旧路；Sema 重解整体删除另立；限定值名 `N::k` 的 Parser
短路不做；非整型 NTTP 常量表达式求值未扩展。

✅ **内置 std shim 进解析期名字表 std 层已完成（BUGS.md B94，docs/learn/83）** ——
★ 起点是用户指着 `semantic_analyzer.cpp:862` 问「**这里是内置类么？**」，随后点破
「**std 里面的应该是 std ns 里面的，不应该是 currentNs**」—— 查实 `std::false_type` /
`std::true_type` 只登记在符号表，AST 无声明节点 ⇒ `seedNameScopes` 灌不进名字表
⇒ `canonical("std::false_type", start)` 空串 ⇒ 落 ④ 兜底按 `m_currentNamespace`
逐级拼候选名：`namespace N { std::false_type x; }` 能过只是外溯到全局拼出原样，
`namespace std { false_type x; }` 把 `std` 当成了当前命名空间层。
① **修法**：构造函数既有的内建名字预置块（`std::declval` 先例，`:1412`）在
`openScope(Namespace, "std")` 与 `leave()` 之间补两行 `declare("false_type"/"true_type",
ScopeBit::Type)`；`canonical` 首段 `std` 外溯到全局层、末段在 `std::` 层查，
③ `registeredType` 命中 `m_classTypes["std::false_type"]`；level 判定与日志行不变。
② **④ 段保留**为遗留兜底，仅更新注释（不再承载 shim）。
③ **观测点是名字表分类不是 rc**：三种探针形态 rc 与日志修前修后逐字节一致
（`N` 内限定名 level 3 无日志 / `std` 内短名 level 2 打既有 `[resolve]` 行 /
`N` 内短名仍拒收），差异在 `classifyParseQualified("std::false_type")` 由 0 变 Type。
测试 `BuiltinStdScope.*` **5 例** + 集成正例 `test_basics_69`（rc=**31**，双对拍 clang）
+ 负例 `test_basics_70`（rc=1，`unknown type name 'false_type'`）；突变 **2/2** 单测侧红
（`tools/verify-builtin-std-scope-mutations.py`：seed-dropped / seeded-at-global-not-std；
集成侧两种突变下 rc 与日志都不变 —— 旁证观测点只能是名字表分类）。
全量 ctest **602/602** 全绿；集成基线 217 → **219** 份，**既有 217 份逐字节零漂移**。
★ **边界**：`std::void_t` / `std::integral_constant` / 完整 std 头文件不做；④ 兜底
删除与其余消费者清点另立；用户重开 `namespace std` 的合法性检查不做。

✅ **限定拼写类内成员类型 + 不完整成员拒收已完成（BUGS.md B92/B93，docs/learn/82）** ——
★ 起点是用户追着 `semantic_analyzer.cpp:767`（别名的 `typeAliases.find(name)`）问
「**这种 typeAlias 是不是也可以**」—— 核实 ② 的别名 / 嵌套类分支和 self 一样假设
`name` 是裸成员名：限定拼写 `A::B::C` 时 `find` 用全名查不到裸键、`qualified`
拼成 `A::B::A::B::C`；但合法指针形态仍靠限定名分支兜底能过（日志走
`[sema:nested]` 而非 `[sema:alias]`）。用户接着给出原例 `A::B::C c;`（值成员）
实测 **rc=139** —— 顺带确认 `A::B b;` 同款：这不是别名解析错，而是缺
「非静态数据成员不得为不完整类型」检查，`alignOf` 在自指布局上无限递归
（clang 对两形态均 rc=1 `field has incomplete type`）。
① **修法 a（B93）**：② 循环里成员名取末段 `member = name.rfind("::") 之后`，
`qualified = cls + "::" + member`，别名查 `typeAliases.find(member)`、嵌套类
比 `nested->name == qualified`（守卫 `registered == qualified` 不变，与 self
判据 `registered == cls` 同口径）；裸名路径逐字节不变。
② **修法 b（B92）**：`processClassDecl` 字段循环 `resolveType` 之后，剥 const 看
值类型：若是类且 `!isCompleteClass(valueType)` 则拒收；`isCompleteClass` =
`m_classTypes` 已登记 **且** `m_classDecls[name]` 不是 `isForwardDecl`（本类自身 /
正在定义中的外层类 / 前置声明都判不完整）；指针 / 引用不剥壳不判，static 成员
不在此循环；诊断复刻 clang 的 aka 形 `field has incomplete type 'C' (aka 'A::B')`。
③ **clang 对照**：`SemaDecl.cpp:19346:ActOnField` / `:19472`（`RequireCompleteSizedType`
→ 字段不完整诊断）/ `SemaLookup.cpp:LookupQualifiedName`（限定名逐段落 DeclContext）/
`checkTypeDeclType`（原拼写 + 反糖 aka）。
测试 `QualifiedMemberType.*` **8 例**（限定自名别名 / 跨层外层别名 / 限定嵌套类 /
完整类值成员放行 / 裸名自指拒收 / 别名 aka 拒收 / 前置声明拒收 / 不完整指针放行）+
集成正例 `test_basics_67`（rc=**3**，两项合一，双对拍 clang）+ 负例 `test_basics_68`
（rc=1，`field has incomplete type 'A::B::C' (aka 'A::B')`）。突变 **2/2** 两侧全红
（`tools/verify-qualified-member-mutations.py`：别名分支退回完整 name ⇒ 正例
`[sema:alias] A::B::C 在类 'A::B' 作用域内` 消失（`has` 模式）/ 不完整检查退场 ⇒
单测进程重新栈溢出（SIGSEGV）、负例诊断消失（`has` 模式））。
全量 ctest **597/597** 全绿；集成基线 215 → **217** 份，**既有 215 份逐字节零漂移**。
★ **边界**：类模板内自引用（`template<class T> struct B { B<T>* next; };` /
`A::B<T>* next;`）仍是既有 rc=139（实例化缓存时机问题，另立一批）；函数返回 /
形参的不完整值类型、数组元素不完整、static 定义期完整性、枚举前置声明未查；
诊断位置锚类声明起点（clang 锚字段名）。

✅ **类内限定拼写的自引用认不出自身类已完成（BUGS.md B91，docs/learn/81）** ——
★ 起点是用户指着 `semantic_analyzer.cpp:758` 问「**如果过来的 name 是
namespace A { struct B { A::B b; } } 是不是解析会出问题，因为过来的 name 是 A::B
实际也就是 B**」—— 实测两面全中：`namespace A { struct B { A::B* p; }; }` 报
`unknown type name 'A::B'`（rc=1），`struct A { struct B { A::B* p; }; };` 更直接
**rc=139**（`resolveType` 无限递归爆栈），clang 两写法都合法。
① **病灶**：`canonical("A::B", "A::B")` 本来就能算出登记名 `A::B`（== 当前类），
但 ② 的自身类判据 `name == unqualifiedName(cls) && registered == cls` 被 B90
加的「裸名要求」挡住；而类类型登记（`m_classTypes` `:2659`、符号表 `define`）在
字段解析 `:2380` **之后** ⇒ ③ `registeredType("A::B")` 查不到，落进限定名分支
`:1244`：命名空间形态的 `lookupVisibleType("A")` 不是类 ⇒ `unknown type name`；
嵌套类形态 `findMemberType(A,"B")` 找到正在解析的 `B` 再 `resolveType` 绕回同一
分支 ⇒ 栈溢出。
② **修法**：② 判据放宽为 `registered == cls && cit->second->classType`（换算登记名
等于当前类即认自身 = injected-class-name 的限定形态）；日志口径分流 —— 裸名维持
`level=1 / isSelfClass=true`（`[sema:self]` 逐字不变），限定拼写给 `level=3` 复用
`resolveType` 的 level 3 返回路径（`type->name == 登记名` 时静默，保住 B90 的
`N::InnerS` 零漂移；相对限定拼写仍打 `[sema:nested]`）；限定名分支加防复入守卫
`if (m->isClass() && m->name == type->name) return m;`。
③ **clang 对照**：`DeclCXX.h:1915:isInjectedClassName` /
`SemaLookup.cpp:4642`（`Type::InjectedClassName` 作 `TagType` 参与嵌套名限定）/
`SemaDecl.cpp:checkTypeDeclType` 同一实体判定（clang 进类体前类名已入作用域，
`A::B` 与 `B` 命中同一声明，无「登记完没有」问题）。
测试 `QualifiedSelfType.*` **6 例**（命名空间限定自名字段 / 嵌套类 / 方法体局部 /
三层相对限定 / 裸名 `[sema:self]` 回归 / 未知限定成员负例）+ 集成正例
`test_basics_65`（rc=**31**，五项合一，双对拍 clang）+ 负例 `test_basics_66`
（rc=1，`no type named 'NoSuch' in 'A'`）。突变 **2/2** 两侧全红
（`tools/verify-qualified-self-mutations.py`：判据退回裸名 ⇒ 正例
`field: self : A::B*` 消失（`has` 模式）/ 限定拼写也标 `isSelfClass` ⇒ 注入
`[sema:self] A::B`（`has-not` 模式））。
全量 ctest **587/587** 全绿；集成基线 213 → **215** 份，**既有 213 份逐字节零漂移**。
★ **边界**：类模板内自引用（`template<class T> struct B { B<T>* next; };` /
`A::B<T>* next;`）仍是既有的 rc=139 —— 实例化缓存要等类体替换完才落，字段里的
`B<T>` 当场再次触发实例化，是**实例化时机**问题，另立一批；`using` 指令 / 内联
命名空间 / 别名命名空间不进表；基类名与静态成员类型的自引用走同一 ② 未单独建例。

✅ **类型名解析收口到作用域表已完成（BUGS.md B90，docs/learn/80）** ——
★ 起点是用户指着 `semantic_analyzer.cpp:1144` 与 `:2238` 问「**符号表里应该是全限定名
比如 A::B::C，这里的 type->name 应该只是个短名**」，顺着查实 `resolveType` /
`lookupVisibleType` 用运行期 `m_currentNamespace` 拼候选名，模板实例在 `main` 按需
触发时它是空串 ⇒ 字段 / 方法体里的短名 `C`、`Inner` 全报 `unknown type name`
（探针 q1 / r1 / r2 / r4 全失败，r3 写全 `N::C` 恰好过）；用户追一句「**这个
lookupVisibleType 感觉不是很好，是不是 parse_scope.cpp:213 那种方式更合理**」——
`ParseScopeTable::canonical(spelled, startPath)` 的层链外溯正是声明语境口径。
① **病灶**：解析类型名靠"当前编译到哪"（运行期状态）而不是"声明在哪"（声明语境）；
模板名 `D<int>` 直接拿源码拼写查全限定键表；克隆实例 `N::D_int` 没走解析期
`openScope`，嵌套类 / 类内别名不在表里。
② **修法**：`lookupVisibleType` 内核改调 `canonical(name, start)`，起点
`start = m_currentClassName.empty() ? m_currentNamespace : m_currentClassName`；
`VisibleType` 字段与既有日志形状保留（类作用域分类要求裸名、非类命中前查符号表
遮蔽、level 3 相对限定名补打 `[sema:nested]` 保住 basics_51）；`resolveType` 的
模板 id / 裸模板名 / 模板模板实参名先 `canonicalQualifiedName` 换算再查
`m_classTemplates` / `m_aliasTemplates`；表补齐别名（`seedNameScopes` 加
`TypeAlias` / `aliasTemplate`，`seedClassScope` 加类内 `typeAliases`）+ 新增
`ParseScopeTable::declareInPath(path, name, bits, scopePath)` + 新增
`registerClassScopeNames(cls)`（`processClassDecl` 里把嵌套类 / 类内别名补登进
`cls->name + "::"` 层）。
③ **沿途两个回归**：新 lookup 先命中全局类 `S` 忽略局部变量遮蔽 ⇒ 在非类命中前查
符号表保住 B37 `ShadowedByLocalVariable`；带限定拼写 `N::InnerS` 触发多余
`[sema:self]` ⇒ self 判据加裸名要求。
④ **clang 对照**：`SemaLookup.cpp:LookupUnqualified` / `LookupQualifiedName`
（沿 `DeclContext*` / `Scope` 链，声明自带词法上下文）/
`SemaTemplate.cpp:CheckTemplateIdType` / `SemaDecl.cpp:PushOnScopeChains`。
测试 `TypeNameScope.*` **9 例**（q1 / 两层命名空间 / 外层类嵌套类型 / 方法体 /
短名模板 id / 实例嵌套类 / 实例类内别名 / 写全不变 / 未知名拒收）+ 集成 tmpl_88
（rc=**127**，八项合一，双对拍 clang）+ 负例 `test_basics_64`（rc=1，诊断
`unknown type name 'NoSuch'`）。突变 **3/3** 两侧全红
（`tools/verify-type-name-scope-mutations.py`：起点退回 `m_currentNamespace` ⇒
tmpl_88 出现 `unknown type name 'Inner'`（`has-not`，★ 是 `Inner` 不是 `C` ——
`N::S` 里 `D<int>` 在命名空间语境先实例化并命中缓存，`E<int>` 的 `Inner` 才是
第一个必须有声明语境的短名）/ 模板名不换算 ⇒ `no template named 'D'` /
不补登实例作用域 ⇒ `unknown type name 'Inner'`）。
ctest 570 → **579**；集成 211 → **213** 份，**既有 211 份逐字节零漂移**。
★ **边界**：`using` 指令 / `inline namespace` / 命名空间别名不进表；命名空间内块
作用域裸变量可见性（B37 旧账）；类外定义限定者链（B60 族）；函数模板限定名调用；
枚举项 / 成员名进表；模板实例命名方式不变（`N::D_int`）。

✅ **对象类型归一改循环 + 收口 normalizeObjectType() 已完成（BUGS.md B89，docs/learn/79）** ——
★ 起点是用户指着 `semantic_analyzer.cpp:5968` 问「**成员解析是不是应该先判断 const
再判断 reference，我看 parseType 都是将 const 放在最外面**」，核对后确认 `const C&`
在 learn/23 之后是 `Reference(Const(C))`（const 在引用**里面**），原来先剥引用
再剥 const 的顺序是对的；用户追一句「**对于 const C* const 呢？**」——
`Const(Pointer(Const(C)))`：外层 const 让「箭头解指针」那步落空，剥出
`Pointer(Const(C))` 时解引用那步已经过去 ⇒ 报
`Cannot access member 'v' on non-class type 'const C*'`（clang 合法）。
① **病灶**：三步归一（箭头 → 引用 → const）是**固定顺序的单趟**，剥壳顺序可以
任意交错就必须做成循环；顺手收口 B88 遗留的「`inferCall` / `inferMember` 各有一份」。
② **修法**：新增 `SemanticAnalyzer::normalizeObjectType(type, derefPointer)` ——
循环剥引用 / 剥 const，指针在 `derefPointer` 为真时只解一层**并置假**
（`C** pp; pp->v` 必须停在 `C*` 继续报错）；`inferMember` 传 `expr.isArrow`，
`inferCall` 恒传 `true`，两个入口改调同一份。
测试 `MemberObjectNormalize.*` **4 例**（`const C* const` / `C* const` / `const C&`
回归 / `const int` 与 `C**` 仍报原诊断）+ 集成 tmpl_87（rc=**63**，四形态字段 +
两形态成员调用，双对拍 clang）+ 负例 `test_basics_63`（rc=1，`on non-class type 'C*'`）。
突变 **2/2** 两侧全红（`tools/verify-object-normalize-mutations.py`：两条观测方向相反 ——
循环退回单趟 ⇒ tmpl_87 出现 `non-class type` 诊断，`has-not` / `derefPointer = false;`
去掉 ⇒ 负例 63 诊断消失、rc 1→0，`has`）。
ctest 566 → **570**；集成 209 → **211** 份，**既有 209 份逐字节零漂移**。
★ **边界**：`const C* const p = &c;` 初始化仍拒收（缺资格转换 `C* → const C*`，但函数
实参路径可过）/ B64（`makeConst` 不归一别名到引用）仍在 / const 写权限检查未做。

✅ **成员调用入口两条前置判据已完成（BUGS.md B88，docs/learn/78）** ——
★ 起点是用户指着 `semantic_analyzer.cpp:4462` 问的那句「**这个地方如果推导出是右值，
然后比如对于 test_tmpl_35_void_t_detect.cpp:77 这种，后面是什么表达式**」，追问
「**是 call 还是 member**」，再追「**查找 begin 的过程是走哪里呢**」。
AST 是 CallExpr → callee MemberExpr → object CallExpr，两层套在一起；
顺着这条链查出**两条前置判据各缺一半**（都与 clang 对拍）：
① **对象归一**：`inferCall` 推 `memberCallClass` 只剥**指针** ⇒ `declval<T>()` 给的
`T&&`、`C& r` 给的 `C&`、`const C` 三者都不是 class ⇒ 主路判据落空、掉进无择优的
兜底路径（`[call] begin() → int (callee type)`）。★ clang 里没有这一步 ——
[expr.type]/1 规定表达式类型**从不带引用**；本仓 `Type` 是语法骨架、保留引用，
省掉一步就静默退化。
② **实参个数**：`inferMember` 查方法固定元数 `-1` ⇒「有同名方法」被当成
「能这样调用」：`declval<OnlyInt>().begin()`（只有 `int begin(int)`）**假阳性**
（clang 替换失败、判 false）。对照 `AddMethodCandidate`（SemaOverload.cpp:8017）
先算 `MinRequiredArgs`、不足即 `Viable=false`。
修法各一处：归一补两步（剥引用 / 剥 const，由外向内）；`MemberExpr::callArity`
记录调用点实参个数（`-1` = 只是成员访问，**不能按 0 筛**，否则 `s.begin` 撞字段名
的形态全死），`findMethodInHierarchy`/`findMethodInClass` 新增 arity 判据。
★ **两条必须同批**：不修①走不到②；只修①会把假阳性从「偶然对」变成「稳定错」
（主路筛掉了，退回兜底又按裸名命中）。
测试 `MemberCallArgs.*` **4 例**（引用对象走主路 / 零实参探测必须失败 / 字段访问
保持 -1 / 重载按元数选）+ 集成 tmpl_86（rc=**95**，六项探测 + 一个重载形态，
双对拍 clang）。突变 **2/2** 两侧全红（`tools/verify-member-call-arity-mutations.py`：
剥引用退场 ⇒ `[class-scoped member call]` 消失；元数不传 ⇒ `(method, virtual)` 出现）。
★ **观测点是日志形状，不是 rc** —— 老路径的兜底对简单形态也能答对，
这本身是「错的是判决走哪条路」的旁证。
ctest 562 → **566**；集成 208 → **209** 份（新增 tmpl_86，并把上一批漏刷的
tmpl_84/85 一并纳入），13 份日志漂移逐份说明：**6 份**「引用/const 对象三行合一行」（basics_21 /
basics_40 / tmpl_35/36/37/39）/ **1 份** `mi_13` 的 `(method, virtual)` → `(method)`
（修正）/ **1 份** `basics_07` 的 `via 'A'`（名字隐藏未实现的既有边界外显）/
**5 份**是上一批未刷基线留下的陈旧产物（`fold_01` 与 `tmpl_80/81/82/83`，
其中 tmpl_80/82 的 rc 1→0 属于上一批的修复）—— 本批自己造成的只有前 8 份。
★ **边界**：名字隐藏（[class.member.lookup]/3）未实现／`inferCall` 与 `inferMember`
各有一份剥 ptr/ref/const，待收口成 `normalizeObjectType()`／`findMethodInClass`
的个数判据是精确相等，默认实参形参的少参调用会被判死。

✅ **模板实参三处「写了但没人看」已完成（BUGS.md B87，docs/learn/77）** ——
★ 起点是用户指着 `semantic_analyzer.cpp:5493`（默认实参填充的 `prior` 构造）与
`template_instantiation.cpp:658`（`substituteType` 的形参分支）问的那句
「**这两个地方如果是 templateParam 一般是什么场景，是嵌套 template 类么**」——
答：直接替换（表里有）是绝大多数；keep-as-is（表里没有）才是"外层形参留给外层"，
嵌套模板类只是它的一个来源。随即用户要例子，探针跑出**三处独立缺口**。
① **空实参表**：`Type::templateArgs` 是裸 vector，`S<>` 与裸 `S` 同形 ⇒
判据 `!templateArgs.empty()` 认不出模板 id：`S<> s;` 报「没给实参」、
`test<int>::test2<>` 报「没有叫 test2 的类型」（诊断都不指向根因）。
② **依赖表达式**：`TemplateArg::valueExpr` 与 `Type::arraySizeExpr` 都是 `ExprPtr`，
替换引擎按 `TypePtr` 递归 ⇒ `grep` 起来 **0 次访问**（`Buf<M + 1>`、`int a[N]`
求值期报「不是常量表达式」）。
③ **跨层默认实参**：`defaultArg` 在克隆 `TemplateDecl` 时整块跳过（同样 0 次）⇒
外层 `T := int` 后内层 `template<class A = T>` 的 A 仍悬空，**字段宽度静默变错**
（0 字节 / 错宽，值小时看不出来）。
★ 三处必须同批：不修①走不到③（空 `<>` 在默认实参填充之前就被拒），
不修③则①修完立刻暴露「默认实参填了个悬空的 T」…… 三层堆在同一条观察链上。
修法各一处：`Type::hasExplicitArgs` 承载 **Empty ≠ Absent**（parser 三处置位，
判据换五处，含 `resolveTypeQualifier` 里程序内部造节点的两处 —— 那两处漏置会让
`Box<int>::value` 立刻红 6 个既有单测）；`substituteType` 的 Array 支与值实参支
接现成的 `cloneExpr`（它本来就会做 NTTP 名替换）；新增 `cloneTemplateParams`，
搬内层模板时把 `defaultArg` 按外层替换表固化。
④ **clang 对照**：`CheckTemplateArgumentList`（无条件按形参表补默认实参，不看
"有没有写 `<>`"—— 写了就一定进了这个函数）/ `S<>` 在 clang 是
`TemplateSpecializationType`（实参可为空）与裸 `S` 是两个 AST 节点 /
`TransformTemplateParameterList` 搬形参表时一并 transform /
`ConstantArrayType` 在 `TransformType` 里一起 Rebuild。
测试 `EmptyTemplateArgs.*` **5 例**（含别名模板 `Alias<>`）+ `DependentExprArgs.*` **3 例** + 集成 tmpl_84
（rc=**70**，空表 + 跨层默认值合一，★ 用 2^32 把 long/int 的宽度差别暴露成返回值）/
tmpl_85（rc=**136**，值实参 + 数组尺寸合一），双对拍 clang。
突变 **4/4** 两侧全红（`tools/verify-empty-template-args-mutations.py`：
判据退场 ⇒ 诊断回落 / 跨层固化退场 ⇒ **rc=100**，编译链接全过、只有字段宽度变 /
值实参退场 / 尺寸位退场）。
ctest 554 → **562**；集成 206 → **208** 份，**既有 206 份逐字节零漂移**。
★ **边界**：内外层同名形参遮蔽（[temp.local]/1）未拒收 —— 需"形参属于哪一层"的
身份概念（本仓形参只有名字没有层级，这正是 keep-as-is 按名查表的同一个根因），另立一批；
替换产物残留形参无自检；函数模板 `f<>()` 与 `new S<>` 的表达式位置未接；
外层部分绑定（`test<int, U>` 里 `A = U`）不固化。

✅ **模板实参三处「写了但没人看」已完成（BUGS.md B87，docs/learn/77）** ——
★ 起点是用户指着 `semantic_analyzer.cpp:5493`（默认实参填充的 `prior` 构造）与
`template_instantiation.cpp:658`（`substituteType` 的形参分支）问的那句
「**这两个地方如果是 templateParam 一般是什么场景，是嵌套 template 类么**」——
答：直接替换（表里有）是绝大多数；keep-as-is（表里没有）才是"外层形参留给外层"，
嵌套模板类只是它的一个来源。随即用户要例子，探针跑出**三处独立缺口**。
① **空实参表**：`Type::templateArgs` 是裸 vector，`S<>` 与裸 `S` 同形 ⇒
判据 `!templateArgs.empty()` 认不出模板 id：`S<> s;` 报「没给实参」、
`test<int>::test2<>` 报「没有叫 test2 的类型」（诊断都不指向根因）。
② **依赖表达式**：`TemplateArg::valueExpr` 与 `Type::arraySizeExpr` 都是 `ExprPtr`，
替换引擎按 `TypePtr` 递归 ⇒ `grep` 起来 **0 次访问**（`Buf<M + 1>`、`int a[N]`
求值期报「不是常量表达式」）。
③ **跨层默认实参**：`defaultArg` 在克隆 `TemplateDecl` 时整块跳过（同样 0 次）⇒
外层 `T := int` 后内层 `template<class A = T>` 的 A 仍悬空，**字段宽度静默变错**
（0 字节 / 错宽，值小时看不出来）。
★ 三处必须同批：不修①走不到③（空 `<>` 在默认实参填充之前就被拒），
不修③则①修完立刻暴露「默认实参填了个悬空的 T」…… 三层堆在同一条观察链上。
修法各一处：`Type::hasExplicitArgs` 承载 **Empty ≠ Absent**（parser 三处置位，
判据换五处，含 `resolveTypeQualifier` 里程序内部造节点的两处 —— 那两处漏置会让
`Box<int>::value` 立刻红 6 个既有单测）；`substituteType` 的 Array 支与值实参支
接现成的 `cloneExpr`（它本来就会做 NTTP 名替换）；新增 `cloneTemplateParams`，
搬内层模板时把 `defaultArg` 按外层替换表固化。
④ **clang 对照**：`CheckTemplateArgumentList`（无条件按形参表补默认实参，不看
"有没有写 `<>`"—— 写了就一定进了这个函数）/ `S<>` 在 clang 是
`TemplateSpecializationType`（实参可为空）与裸 `S` 是两个 AST 节点 /
`TransformTemplateParameterList` 搬形参表时一并 transform /
`ConstantArrayType` 在 `TransformType` 里一起 Rebuild。
测试 `EmptyTemplateArgs.*` **5 例**（含别名模板 `Alias<>`）+ `DependentExprArgs.*` **3 例** + 集成 tmpl_84
（rc=**70**，空表 + 跨层默认值合一，★ 用 2^32 把 long/int 的宽度差别暴露成返回值）/
tmpl_85（rc=**136**，值实参 + 数组尺寸合一），双对拍 clang。
突变 **4/4** 两侧全红（`tools/verify-empty-template-args-mutations.py`：
判据退场 ⇒ 诊断回落 / 跨层固化退场 ⇒ **rc=100**，编译链接全过、只有字段宽度变 /
值实参退场 / 尺寸位退场）。
ctest 554 → **562**；集成 206 → **208** 份，**既有 206 份逐字节零漂移**。
★ **边界**：内外层同名形参遮蔽（[temp.local]/1）未拒收 —— 需"形参属于哪一层"的
身份概念（本仓形参只有名字没有层级，这正是 keep-as-is 按名查表的同一个根因），另立一批；
替换产物残留形参无自检；函数模板 `f<>()` 与 `new S<>` 的表达式位置未接；
外层部分绑定（`test<int, U>` 里 `A = U`）不固化。

✅ **布尔/字符字面量作 NTTP 常量表达式已完成（BUGS.md B86，docs/learn/76）** ——
★ 起点是 `git pull` 后用户要看的 **TODO.md O 组**（远端 2026-12-07 实测登记），
第 1+2 条正是上一批（learn/75）同一函数的邻居：上批只覆盖「**名字**开头」，
`KwTrue/KwFalse` 与 `CharLiteral` 两支仍是光秃秃的字面量分支。
① **两层病灶**（只修一层都不可观测）：**语法层** —— 四支字面量分支里只有
`-IntLiteral`/`IntLiteral` 带 `isExprContinuation` 前瞻，`true` 被当成整个实参吃下、
`+ 1` 让 `expect('>')` 失败 ⇒ 整条声明退回比较链 ⇒ 报 `use of undeclared identifier 'K'`；
**求值层** —— 即便放行，`foldNode` 的 Binary/Unary 只认 `NodeKind::IntLiteral`，
`BoolLiteral`/`CharLiteral` 折不出来 ⇒ 报「不是常量表达式」。
② **修法**：两支补齐同款前瞻（判据仍是那一条「后面还接着运算符吗」）；
折叠输入面收成 `literalValue(ExprPtr) -> optional<IntegralValue>`，Int/Bool/Char 三选一
（v1 只返回值；同日做 O 组第 3 条时改成「值 + 形态」，见 ⑤）。
③ **裸字面量不动**：`K<true>` / `K<'a'>` 无运算符跟随 ⇒ 前瞻不触发 ⇒ 仍走专用分支
（形态 bool/char，Itanium 编码 `Lb1E`/`Lc97E` ≠ `Li1E`）—— 这是零漂移的前提。
④ **clang 对照**：clang 没有「字面量专用分支」，`K<true>` 与 `K<true + 1>` 都走
`ParseConstantExpressionInExprEvalContext`，形态由 `ExprConstant` 的 APValue 定；
本仓保留专用分支是因为裸字面量的**形态**要在 parser 层进实例键。
测试 `ConstFoldLiterals.*` **7 例**（bool 参与算术 / char 参与算术 / 逻辑折成 bool /
三元选边 / 裸字面量仍走专用分支 / 结果形态随 usual arithmetic conversions / int 运算仍 int）+ 集成 tmpl_82（rc=**191**，六形态合一）+ tmpl_83（rc=**43**），双对拍 clang。
突变 **4/4** 两侧全红（`tools/verify-nttp-literal-expr-mutations.py`：前瞻退场 ⇒
诊断回落成 `use of undeclared identifier 'K'`（'has-not' 模式，★ 突变后合法程序被拒、
运行 rc 无从谈起）/ 布尔取值取反 ⇒ rc **172** / 字符取值整体 +1 ⇒ rc **193**）。
ctest 546 → **553**；集成 204 → **206** 份，**既有 204 份逐字节零漂移**。
⑤ **同日续做 O 组第 3 条**（learn/76 v2）：折叠器造结果字面量不传 `literalType` ⇒ 形态退回 int，
`template<auto N>` 下 `A<4L + 1>` 与 `A<5>` **撞同一实例键**（clang 是 long 5 / int 5 两个特化）。
修法：`literalValue` 返回「值 + 形态」，Binary 结果按 `usualArithType` 取宽（bool/char 提升为 int，
long 家族压过 int），一元负号不改形态。★ **值一样、身份不同**的错误 —— 运行 rc 抓不到（5 还是 5），
观测点只能是日志里的推导类型（突变 `folded-type-dropped` 因此必须用 'has' 模式；
★ 第一版脚本把 'has' 落到 'run' 分支，`43 == "'N' := long"` 恒假 ⇒ **假通过**，补分支才抓住）。
补 2 单测 + 集成 tmpl_83（rc=**43**）。文件 docs/learn/76 + BUGS.md B86 + TODO.md O 组第 1/2/3 条划线。
★ **边界**：形态只分两级（int / long 家族，`unsigned long` 与 `long` 未区分）/ 一元 `!true`·`-'a'` 不折 /
短路常量消除未做（O 组第 5 条）/ `K<'a' < 'b'>` 仍失败（O 组第 7 条，
`isExprContinuation` 刻意不含 `Less/Greater`）。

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

### 历史批次索引（74 批 → 产物指针）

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

| 64 | 全局类对象完整存储与地址表示（BUGS.md B50） | learn/72 ｜ B50 ｜ tests×4 |
| 65 | 多继承虚表与 Itanium ABI 对齐（BUGS.md B80/B81/B82） | learn/73 ｜ B80/B81/B82 ｜ tests×4 |
| 66 | 对象布局与虚表组统一定稿（TODO §N4，BUGS.md B83/B84） | learn/74 ｜ B83/B84 ｜ tests×3 |
| 67 | 模板实参的类型/表达式分界（BUGS.md B85） | learn/75 ｜ B85 ｜ tests×3 |
| 68 | 布尔/字符字面量作 NTTP 常量表达式（BUGS.md B86） | learn/76 ｜ B86 ｜ tests×3 |
| 69 | 模板实参三处「写了但没人看」（BUGS.md B87） | learn/77 ｜ B87 ｜ tests×4 |
| 70 | 成员调用入口两条前置判据（对象归一 + 实参个数，BUGS.md B88） | learn/78 ｜ B88 ｜ tests×3 |
| 71 | 对象类型归一改循环 + 收口 normalizeObjectType()（BUGS.md B89） | learn/79 ｜ B89 ｜ tests×3 |
| 72 | 类型名解析收口到作用域表（显式声明语境 + canonical 语义，BUGS.md B90） | learn/80 ｜ B90 ｜ tests×3 |
| 73 | 类内限定拼写的自引用认不出自身类（injected-class-name 限定形态，BUGS.md B91） | learn/81 ｜ B91 ｜ tests×3 |
| 74 | 限定拼写类内成员类型 + 不完整成员拒收（BUGS.md B92/B93） | learn/82 ｜ B92/B93 ｜ tests×3 |
| 75 | 内置 std shim 进解析期名字表 std 层（BUGS.md B94） | learn/83 ｜ B94 ｜ tests×3 |
| 76 | Parser 名字角色谓词收口 + 模板实参纯值名短路（BUGS.md B95） | learn/84 ｜ B95 ｜ tests×1 改契约 |
| 77 | Parser 协作者收口 + 模板默认实参表达式 + 数组 type-id（BUGS.md B96） | learn/85 ｜ B96 ｜ tests×4 |
| 78 | 字面量形态判定收口到 LiteralReader（commit 7556938） | learn/86 ｜ tests×1 改契约 |
| 79 | M0 运算符重载（BUGS.md B97） | learn/87 ｜ B97 ｜ tests×5 |
| 80 | 模板形参可见性收进解析期作用域表（BUGS.md B98） | learn/88 ｜ B98 ｜ tests×4 |

### 交接状态

**未做（按优先级）**：★ **本文件不维护待办清单** —— 统一到 `docs/ROADMAP.md` §0（当前优先级 = 执行序）。
要点：§0.1 批 0（~~按值返回+拷贝省略~~ ✅ learn/57；~~实例化 5.8 克隆嵌套类~~ ✅ learn/56；
~~成员模板的形参表收口~~ ✅ learn/58；~~引用的别名语义（B6）~~ ✅ learn/59；
~~批 0-3 全局类对象（B50）~~ ✅ learn/72）→
★ 另有 **B57**（函数模板上的模板模板形参推导 + 默认实参填充，**自由与成员同款**）
+ **B58**（const / 右值引用形参按值传，实参可能是右值）
+ **B60/B61/B62/B63/B64**（2026-11-12 登记：类外定义限定者判据整条链 / 类模板静态成员类外定义 /
类体 static 成员解析日志空名 / Sema `stack@` 与 CodeGen 槽位不同源 / `const T&` 的两种表示
—— 见 ROADMAP §0.1 批 0-6~0-10；★ B59 已被同日的「模板限定表达式丢失多级链」占用，故顺延）
+ **B74**（自由函数重载的符号定名冲突 `symbol 'f' is already defined` —— 符号怎么定名，
不是名字怎么查；改 Itanium 式形参 mangling，会牵动 CodeGen/链接器/全部基线）
+ ~~**B80/B81/B82**（多继承虚表三条 ABI 偏差）~~ ✅ learn/73 —— 剩余同族边界：虚继承的
vbase 偏移 / 协变返回的双调整（B65 族）/ construction vtable / 菱形下同基类两子对象的段归属 →
**§0.2 主线 L 对象模型与布局**（★ 2026-11-20 用户定向："不只是模板，是 C++ 原理 + 布局原理"；
L1 对齐与 `sizeof`/`alignof` → L2 EBO + [class.prop] + 拷贝/移动语义 → L3 虚继承 →
L4 对象生命周期 → L5 可选 位域/union）→
**§0.3 主线 M STL 还原与自举**（★ 同日第二次定向："还原 STL 主要数据结构，从它们实际出发理解 STL 编译器"；★ **不是从零写 STL** —— ministl 已有 5826 行但跑在宿主 clang 上，M 线是**让 minicc 编得过它**，验收标准是**双栖**；M0 运算符重载是硬门槛（✅ 已完成 learn/87：成员 `[]`/`=`/`()`/`*`/前缀 `++`、非成员 `<`）→ M1 vector → M2 list → M3 iterator_traits（`traits<T*>` 偏特化探针已通）→ M4 allocator → M5 map/set/unordered_map → M6 可选）→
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
