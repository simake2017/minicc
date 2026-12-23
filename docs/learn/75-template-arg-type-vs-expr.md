# 75. 模板实参的「类型 vs 表达式」分界

> 定位：`Box<a + 1>` / `Box<foo()>` 这类**名字开头**的实参，在 parseType 读不成
> 一条完整 type-id 时，必须整条回滚按常量表达式重解析。
> 读者：模板实参解析、tentative parsing、NTTP 求值的开发者。
> 审法：先看判据是不是只有一条，再看回滚干不干净（游标 + 日志），最后看诊断指向哪。
> 语义 oracle 为本机 clang++-18，源码坐标来自本机 LLVM 工作树。

## §0 定位与能力清单

| 写法 | 修前实测 | 修后实测（clang 同值） |
|---|---|---|
| `Box<a>`（全局 `const int a = 5`） | 5 | 5（**路径不变**，零漂移） |
| `Box<k>`（局部 `constexpr int k = 4`） | 4 | 4（路径不变） |
| `Box<ns::K>`（命名空间常量） | 7 | 7（路径不变） |
| `Box<a + 1>` | ❌ `use of undeclared identifier 'Box'` | **6** |
| `Box<a * 2>` | ❌ 同上 | **10** |
| `Box<-a>` | ❌ 同上 | **251**（= -5） |
| `Box<a ? b : a>` | ❌ 同上 | **2** |
| `Box<foo()>` | ❌ `use of undeclared identifier 'Box'` | ❌ `non-type template argument is not a constant expression`（值本身另做） |
| `Vec<Box<foo()> >` | ❌ `Unexpected token '>'` | ✅（内层同样按表达式解析） |

修前那两条诊断都**指在 `Box` 上**、完全不提实参 —— 因为整条声明已经退化成
比较链 `Box < a + 1 > b`。

## §1 理论背景

- **[temp.arg]/2**：

  > In a template-argument, an ambiguity between a type-id and an expression is
  > resolved to a type-id, regardless of the form of the corresponding
  > template-parameter.

  关键在 **ambiguity** 三个字：只有「两边都读得通」时type-id 才优先。`a + 1` 读到
  `a` 就断了（下一个是 `+`），它**根本不是**一条完整的 type-id，所以这条规则根本没被触发 ——
  它是表达式。

- **编译原理对应物**：这是最典型的**语法歧义**（type-id 与 expression 共享标识符前缀），
  在递归下降里靠 **tentative parsing**（试探 + 回滚）解决：先试 A 分支，成功后看
  后继 token 是不是分界符，不是就整体回滚走 B 分支。clang 的
  `TentativeParsingAction` 与本仓的 `TokenCheckpoint` 是同一个东西。

- **为什么分界符是 `,` 和 `>`**：模板实参表里，一个实参后面只可能是
  `,`（还有下一位）或 `>`（表结束）。别的一律说明这一位没读完。

## §2 设计决策

### 2.1 分界只有一条判据

```text
试探 parseType()
  ├── 成功 且 停在 ',' / '>' 上  ⇒ commit，这一位是类型实参
  ├── 成功 但 停在别处（+ * ? (）⇒ 回滚游标，按常量表达式重解析
  └── 抛 ParseError（-a 之类）   ⇒ 回滚游标，按常量表达式重解析
```

判据是「**试探结束位置**」，不是「第一个 token 是什么」。这一点决定了它的完备性：

| 备选判据 | 为什么不够 |
|---|---|
| 第一个 token 是标识符 ⇒ 表达式 | `Box<int>` 的第一个 token 也是标识符 |
| 第一个 token 后面是 `(` ⇒ 表达式 | `Box<f(3)>` 是表达式，但 `Box<A(3)>` 是 functional cast |
| 补齐入口清单（`-`+名字、名字+`(`、名字+`?`…） | 永远补不全：`sizeof(...)`、`a[0]`、字面量后缀…… |

### 2.2 表达式是兜底，不是特例

修前 `parseTemplateArgumentList` 有**三个**表达式入口：`(` 开头、`!` 开头、
字面量后面跟运算符（两处 `goto`）。三张网各有各的洞，`a + 1` 从三个洞中间漏下去。
修后把「类型试探」放在兜底位置：**读不成类型的一律走表达式**，特例只剩字面量/布尔/字符
这些有独立取值逻辑的分支。

### 2.3 旧路径的后续演变（docs/learn/84 已偿还一半）

本批落地时 `Box<a>` 的 `a` 后面就是 `>`，试探成功 ⇒ 仍登记为**类型实参**，仍由
Sema 在 NTTP 位用常量表重解（`semantic_analyzer.cpp` 里 `lookupConstValue` 那条）。

后续批次（B95）把**纯值名的判定搬到了 parser**：`Parser::isValueOnlyName`（委托
Sema 活作用域表）命中时直接走常量表达式分支，日志变为 `[fold]` + `常量表达式实参
求值`，`test_tmpl_76` 一份基线有意刷新。Sema 侧的重解仍保留给依赖模板形参
（`Buf<N>`）、未知名字（`Buf<q>`）等路径，没有整段删除。

| 为什么不顺手把 Sema 的重解全删掉 | 代价 |
|---|---|
| 依赖形参仍须保持 Type 形态交替换期 | `containsTemplateParam` 只看 Type 节点；Parser 不知道替换后的值 |
| 判据会分叉 | 别名模板那边（`expandAliasTemplate` 的实参循环）仍有一份同款重解 |

代价是记下一笔债：**同一个语义（这一位是值）现在有一条 parser 主路 + 一条 Sema
兜底**。将来若 Parser 能按模板形参表判断实参位期望、并覆盖依赖替换，可以一次性删掉
Sema 的猜测、一次性刷基线。

### 2.4 回滚必须连日志一起回

`TokenCheckpoint`（`parser.h`）构造时压入日志缓冲栈帧，析构时：

```text
commit  ⇒ 缓冲落盘（外层还有试探就并入外层）
未 commit ⇒ 缓冲丢弃 + 游标复位
```

`Box<a + 1>` 里的 `a` 会被 `parseType` 吃一次再吐回来，若日志不回卷，流水里就会留下
一条 `[parse:type] base = a (class/tparam)` 的**幽灵行** —— 读者会以为 parser 真把它
当类型了。单测 `TrialLogsVanishOnRollback` 与突变 `rollback-keeps-logs` 一起钉住这条。

## §3 真实版多做了什么、为什么

- clang 的 `ParseTemplateArgument` 是**三段试探**：`isCXXTypeId` → template-template
  argument 试探 → 常量表达式。第三段是兜底，不是特例清单。
- `isCXXTypeId` 能问名字（"Sema 说这不是类型名"），所以它**不需要回滚**就能判准；
  本仓 parser 没有名字事实（Stage 3 之后全在 Sema），只能靠「试完看后继 token」，
  这是同一个思路下的替代实现。
- clang 在试探前 `EnterExpressionEvaluationContext(ConstantEvaluated, EK_TemplateArgument)`，
  把「这一位是常量表达式」的上下文先立起来 —— 本仓把求值推到 Sema，这层省了。
- clang 的诊断带完整位置；本仓 `Type` / `TemplateArg` **都没有 location 字段**，
  所以 `Box<foo()>` 的诊断位置是 `1:1`（见 §7）。

## §4 clang 源码对照表

| clang 源码位置 | 本实现位置与简化 |
|---|---|
| `clang/lib/Parse/ParseTemplate.cpp:ParseTemplateArgument`（三段试探，表达式兜底） | `Parser::parseTemplateArgumentList` 的 else 分支 |
| `clang/lib/Parse/Parser.cpp:Parser::isCXXTypeId`（问 Sema：这是不是 type-id） | 省掉 —— 改为「试探 parseType + 看后继 token」，本仓 parser 无名字事实 |
| `clang/lib/Parse/Parser.cpp:TentativeParsingAction`（Commit/Revert） | `Parser::TokenCheckpoint`（游标 + 日志缓冲栈） |
| `clang/lib/Sema/SemaTemplate.cpp:ActOnTemplateTypeArgument` / `ActOnTemplateArgument` | `TemplateArg::ofType` / `ofValue` |

以上锚点只用 rg 核实函数定义位置，不移植上游代码。

## §5 可复现实验命令

```bash
cmake -S . -B build-linux -DCMAKE_CXX_COMPILER_LAUNCHER=ccache -DCMAKE_C_COMPILER_LAUNCHER=ccache
cmake --build build-linux -j6 --target minicc unit_tests
./build-linux/unit_tests --gtest_filter='TemplateArgExpression.*'
ctest --test-dir build-linux -j6
python3 tools/verify-template-arg-expr-mutations.py
./logdiff.sh diff

# 对拍（四种形态合一，rc 应为 70）
clang++-18 -std=c++20 -w tests/tmpl/test_tmpl_80_nttp_expr_name_forms.cpp -o /tmp/c80 && /tmp/c80; echo $?
./build-linux/minicc tests/tmpl/test_tmpl_80_nttp_expr_name_forms.cpp -o /tmp/m80 && /tmp/m80; echo $?

# 诊断对拍（本仓 rc=1 / clang rc=0：求值器还没支持函数调用）
./build-linux/minicc tests/tmpl/test_tmpl_81_nttp_call_arg_unsupported.cpp -o /tmp/m81 2>&1 | grep ERROR
```

| 验证 | 结果 |
|---|---|
| 新增单测 | `TemplateArgExpression.*`：7/7 |
| 全量 ctest | 546/546（含模板 01..10 红线） |
| 集成 `tmpl_80`（四种形态） | minicc 70 / clang 70 |
| 集成 `tmpl_81`（`Box<foo()>`） | minicc rc=1 `not a constant expression` / clang rc=0 |
| 突变 3/3 | 单测全红 + 集成观测全红（见下） |
| 既有 202 份集成基线 | **逐字节零差异** |

突变清单（`tools/verify-template-arg-expr-mutations.py`）：

| 突变 | 单测 | 集成观测 |
|---|---|---|
| 后缀判据退场（`isTypeArg = true`） | 红 | 诊断回落到 `use of undeclared identifier 'Box'`（文案消失） |
| 常量求值失败不报错（退化成 0） | 红 | `Box<foo()>` 静默变成 `Box_0`，运行 rc=1 → **0** |
| 回滚保留试探日志 | 红 | 流水里冒出 `base = a (class/tparam)` 幽灵行 |

★ 前两条的集成观测**不是运行 rc**：第一条的突变结果是「合法程序被拒」，第二条才是真跑的
值。所以 `has` / `has-not` / `run` 三种观测模式并存，各管自己那类证据。

## §6 关键过程 ASCII 图

```text
Box<a + 1> b;

parseTemplateArgumentList
  │  first token 'a' 不是 '(' '!' 字面量 ⇒ 进 else
  ▼
  ┌── TokenCheckpoint 开（游标 + 日志缓冲）──────────────┐
  │   parseType()                                        │
  │     ├ [parse:type] base = a (class/tparam)   ← 试探期日志（缓冲里）│
  │     └ 返回 Class("a")，游标停在 '+'                   │
  │   后继 = '+'  ⇒ 不是 ','/'>'  ⇒ isTypeArg = false      │
  └── 未 commit ⇒ 游标回卷、缓冲丢弃 ────────────────────┘
  ▼
  goto parseConstExprArg
  │  m_stopAtGreater = true；parseExpression() 读 a + 1
  │  TemplateArg{Integral, valueExpr = a + 1}
  ▼
Sema：evaluateIntegral ⇒ 6 ⇒ instance Box_6

对照：Box<a>
  parseType ⇒ Class("a")，游标停在 '>' ⇒ commit ⇒ (type) a
  Sema 在 NTTP 位查常量表 ⇒ 重解成 5 ⇒ instance Box_5（原路不动）
```

## §7 边界与观测点

- **constexpr 函数调用求值未做**：`Box<foo()>` 的 parser 判定已经正确，但
  `ConstantFolder::evaluateIntegral` 只认折叠后的字面量（Binary / Unary / Conditional /
  Comma / 常量变量），没有函数体解释执行。这一条单列一批（[expr.const]、局部变量、
  递归、越界检查）。
- **诊断位置是 `1:1`**：`Type` 与 `TemplateArg` 都没有 location 字段，
  `getOrInstantiateClass` 一路传的是空 `SourceLocation`。要精确指向实参得先给
  `TemplateArg` 加位置。
- **`>` 歧义不改**：`m_stopAtGreater` 的现状是「裸 `>` 截断表达式」，要比较就加括号
  `Box<(a > b)>`；`Box<a > b>` 仍按类型读。
- **`>>` 无需拆分**：词法器不合并 `>>`（`lexer.cpp` 的 `'>'` 分支只产出单个 `Greater`），
  嵌套模板天然是两个 token。
- 日志观测点：`[parse:targ] ★ non-type argument (NTTP): constant expression '...'`、
  `— (value) <constant expression>`、`[sema:targ] ⤷ 常量表达式实参求值 ... ⇒ N`；
  诊断观测点：`non-type template argument is not a constant expression`。

## 演进记录

| 日期 | 版本 | 变化 |
|---|---|---|
| 2026-12-08 | v1 | 名字开头实参的类型/表达式分界（试探 parseType + 后继 token 判据）；7 单测、2 集成、3 突变；既有基线零漂移 |
