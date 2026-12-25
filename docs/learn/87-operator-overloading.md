# 87. 运算符重载（M0）：运算符语法节点 + Sema 合成调用 + CodeGen 复用调用通道

> 定位：主线 M（STL 还原与自举）的第一块硬门槛 M0。没有 `operator[]` / `operator=`，
> `vector` 连接口都声明不出来；本轮先让六类算术/下标/调用运算符从解析到运行打通，
> 但**不新增 AST 节点种类**——保留原 `BinaryExpr` / `UnaryExpr` / `IndexExpr` /
> `AssignStmt`，由 Sema 在 `operatorCall` 槽里回填一个合成 `CallExpr`，CodeGen 复用
> 既有的成员/自由函数调用发射通道。
> 语义 oracle：`clang++-18 -std=c++20`。

## §1 理论背景

- **[over.oper]/1**：`operator@` 是**函数名**，走普通重载决议；但 `operator[]`、
  `operator()`、`operator=` 只能声明为类的非静态成员（因为左操作数绑定到对象自身）。
- **[over.match.oper]**：候选集 = 左操作数类（及其基类）的成员候选 + 全局非成员候选。
  成员候选的显式实参表**不含隐式对象**（`a + b` 的 `operator+(b)` 是一个实参），
  非成员候选的实参表包含全部操作数（`operator+(a, b)` 两个实参）。
- **[over.best.viable]**：可行候选先按引用绑定（[dcl.init.ref]）过滤，再按
  「精确匹配 > 隐式转换」排序；并列最佳报 ambiguous。
- **[class.member.lookup]/3**：派生类声明的同名成员会**隐藏**基类同名成员，候选集不再向基类外溯。
- **[over.sub] / [over.call] / [over.ass]**：下标、调用、赋值分别把 `v[i]`、`v(args)`、
  `a = b` 交给同名成员运算符；下标返回左值引用时 `v[i] = x` 才能写回原对象。
- **[class.copy.assign]**：用户声明的 `operator=` 是拷贝/移动赋值特殊成员的一种形态，
  必须打上 special-kind 标，避免编译器再合成同签名版本。
- **[conv.lval]/[expr.type]**：表达式类型从不带引用；汇编层引用是地址，值语境消费
  `T&` 返回值时必须按所指宽度加载（`emitReferenceResultLoad` / `emitValueExpr`）。
- **编译原理概念**：名称修饰（name mangling）与符号唯一性 —— `operator+` / `operator<`
  若直接净化会撞同一汇编标签，必须在定名阶段映射成不同安全名。
- **clang 源码对照表**：

| clang 位置（文件:函数） | 本实现位置 | 简化了什么 |
|---|---|---|
| `clang/lib/Sema/SemaOverload.cpp:AddOperatorCandidates` | `SemanticAnalyzer::collectMemberOperatorCandidates` / `collectFreeOperatorCandidates` | 只处理当前已实现的六类运算符；不做重写候选（如 `a != b` 重写为 `!(a==b)`） |
| `clang/lib/Sema/SemaExpr.cpp:BuildOverloadedBinOp` | `SemanticAnalyzer::resolveBinaryOperatorOverload` | 保留原 `BinaryExpr` + `operatorCall`，不建 `CXXOperatorCallExpr` 节点种类 |
| `clang/lib/Sema/SemaExpr.cpp:BuildOverloadedUnaryOp` | `SemanticAnalyzer::resolveUnaryOperatorOverload` | 仅 Neg / Not / Deref / Addr / PreInc；无可选时回退既有指针诊断 |
| `clang/lib/Sema/SemaExpr.cpp:CreateOverloadedArraySubscriptExpr` | `SemanticAnalyzer::inferIndex` 的 `operator[]` 分支 | `operator[]` 仅成员单参；无 `at()/set()` 旧约定时零漂移 |
| `clang/lib/Sema/SemaOverload.cpp:AddMethodCandidate` | `SemanticAnalyzer::selectOperatorCandidate` | 精确 rank 0 / 转换 rank 1 两级；复用 `pickBestByArgs` 口径 |
| `clang/lib/Sema/SemaDeclCXX.cpp:ActOnFinishCXXMember` | `SemanticAnalyzer::synthesizeSpecialMembers` 的用户 `operator=` 打标 | 只识别 self 引用形参的拷贝/移动赋值 |
| `clang/lib/CodeGen/CGExpr.cpp:EmitLoadOfLValue` | `CodeGen::emitReferenceResultLoad` / `emitValueExpr` | 只对标量引用加载；类/数组引用保持地址约定 |
| `clang/lib/AST/ItaniumMangle.cpp` 运算符编码 | `operatorSafeName` + `memberMethodSymbolName` | 教学版可读符号映射（`operator_plus` 等），`operator=` 保持旧拼写 |

## §2 设计决策

1. **AST 不新增节点种类**：运算节点仍是 `BinaryExpr/UnaryExpr/IndexExpr/AssignStmt`；
   命中重载后 Sema 把合成 `CallExpr` 挂到 `operatorCall`。CodeGen 看到 `operatorCall`
   就转走既有调用发射，避免为每个运算符复制一套代码生成路径。
2. **候选收集与决议统一**：`OperatorCandidate{decl, isMember, memberClass, argTypes,
   argIsLValue}`；成员候选沿基类链 BFS（遇同名声明即隐藏基类），非成员候选扫描
   `m_functions` 中 `ownerClassName` 为空且未被模板实例改名者；`selectOperatorCandidate`
   统一查引用绑定与 `typeCompatible`、按 rank 择优、并列报歧义并做 `checkMemberAccess`。
3. **符号定名先于汇编净化**：`operatorSafeName` 把 `operator[]`/`operator()`/`operator++`/
   `operator+`/…映射为互异名（`operator_subscript`/`operator_call`/`operator_inc`/
   `operator_plus`…）；`operator=` 原样保留，既有合成特殊成员符号零漂移。
4. **用户 `operator=` 优先级**：`visit(AssignStmt)` 在合成特殊成员/平凡复制之前查
   `findUserAssignOperator`；`synthesizeSpecialMembers` 为用户声明的同签名 special
   member 打 `CopyAssign/MoveAssign` 标，防止再合成冲突版本。
5. **引用返回与值加载分工**：函数/运算符返回 `T&` 时 `rax` 是地址；
   `ReturnStmt` 用 `emitAddressOf` 交出地址，调用点用 `emitValueExpr` 只在值语境
   （初始化、赋值右值、实参、算术操作数、条件、return 值）按宽度加载。
6. **诊断与 clang 对齐**：`invalid operands to binary expression ('S' and 'S')`、
   `type 'S' does not provide a call operator`、`no matching function for call to object
   of type 'S'`、`expression is not assignable`、歧义 `use of overloaded operator '<'
   is ambiguous (with operand types 'S' and 'S')`、非成员成员限定
   `overloaded 'operator[]' must be a non-static member function`。

```text
v[1] = 25
  │
  ├─ Parser: IndexExpr(Var v, Int 1) 塞进 AssignStmt.target
  │
  ├─ Sema::visit(AssignStmt)
  │    inferIndex(v[1]) ──► classDeclaresMethodInHierarchy("Vec","operator[]")
  │         └─ collectMemberOperatorCandidates(Vec, operator[], arity=1)
  │              └─ selectOperatorCandidate → Vec::operator[](int) → int&
  │         └─ expr.operatorCall = CallExpr(MemberExpr(v,"operator[]"), [1])
  │    targetType = int&（左值引用 ⇒ 可赋值）
  │
  ├─ Sema::visit(AssignStmt) 目标 Index 有 operatorCall：
  │    CodeGen push 25 → emitExpr(operatorCall) ⇒ rax = &v.data[1]
  │    pop 25 → movl %eax,(%rcx) 写回
  │
  └─ return v[1]：ReturnStmt 值语境 emitValueExpr(IndexExpr)
       visit(IndexExpr) operatorCall ⇒ rax=&v.data[1]
       emitReferenceResultLoad(int&) ⇒ movl (%rax), %eax
```

## §3 判定规则与观测点

| 形态 | 决议结果 | 日志观测 |
|---|---|---|
| `v[1]`（成员 `int& operator[](int)`） | 成员候选 1 个 | `[oper] ★ 成员 Vec::operator[](1 args) → int&`、`(operator[] 重载)` |
| `v[1]`（类有 `at()` 无 `operator[]`） | 回落旧约定 | `(sugar for V.at(i))`（零漂移） |
| `a(3)`（成员 `operator()(int) const`） | 改写为 `MemberExpr(a,"operator()")` | `[call] Add.operator()(1 args)` |
| `*i` / `++i`（成员 `operator*`/`operator++`） | 一元成员候选 arity 0 | `[oper] ★ 成员 It::operator*(0 args) → int&` |
| `a < b`（非成员 `operator<`） | 自由候选 arity 2 | `[oper] ★ 非成员 operator<(2 args) → bool` |
| `a < b`（同名成员 + 非成员都精确匹配） | 并列最佳 | `use of overloaded operator '<' is ambiguous` |
| `v[0] = 5`（`operator[]` 返回 `int`） | 非左值引用 | `expression is not assignable` |
| 非成员 `operator[]/()/=` | Parser 拒收 | `overloaded 'operator[]' must be a non-static member function` |

## §4 实验与验证

```bash
cmake --build build-linux -j6
ctest --test-dir build-linux --output-on-failure
./build.sh && ./logdiff.sh diff
python3 tools/verify-operator-overload-mutations.py
```

- 单测 `tests/unit/test_operator_overload.cpp` **11 例**（成员 `operator[]`/`operator()`/
  `*`/`++`、非成员 `<`、用户 `operator=`、符号互异、缺操作符诊断、非成员 `operator[]`
  拒收、`operator()` 元数不匹配、非引用下标赋值诊断）。
- 集成正例 `tests/lang/test_basics_71_operator_overload.cpp`：`rc=127`，与
  `clang++-18` 逐值对拍（`[]`/`=`/`()`/`*`/`++`/非成员 `<`/`Box::operator=` 七项 + 符号碰撞防回归）。
- 集成错误用例：`test_basics_72`（无可运算符）、`test_basics_73`（非成员 `operator[]`）、
  `test_basics_74`（下标返回非引用赋值），均 rc=1 且文案与 clang 对齐。
- 突变验证 `tools/verify-operator-overload-mutations.py` **3/3 两侧全红**：
  `operator[]` 分支退场（回落 `at()/set()` 编译失败）、非成员候选退场（`<` 不可用）、
  `operatorSafeName` 退场（`operator+`/`operator-` 汇编重定义）。
- 全量 **ctest 631/631**；集成基线 226 份逐字节零差异。
  ★ 唯一有意行为漂移：`test_tmpl_15_deduce_forms` 的 `run-rc` 由旧值（149/53 不稳定）
  变为 **0**（与 clang 一致）—— 引用返回改为交地址 + 值语境 `emitValueExpr` 装载，
  修掉了「`int r1 = echo(a);` 把返回地址当 int 存」的既有缺陷。

## §5 边界

- 只实现本次 M0 六类：成员 `operator[]`、`operator=`、`operator()`、`operator*`、
  前缀 `operator++`，以及非成员比较/算术运算符；`operator->`、`operator new/delete`、
  转换运算符、后缀 `operator++(int)`、复合赋值 `+=` 等未做。
- 重写候选（`a != b` 由 `operator==` 重写、比较运算符合成）未做；模板化的运算符函数
  只走非模板自由候选，模板成员运算符待后续。
- 运算符默认实参、成员运算符的 const/非 const 对象限定（ref-qualifier）未建模。
- 用户 `operator=` 未做返回值参与表达式和完整重载集排序（按 `pickBestByArgs` 选首个可行）；
  `operator[]` 目前要求恰好一个显式参数。
- 引用返回的临时对象生命周期延长、返回局部引用等诊断未做（延续 learn/59 边界）。
