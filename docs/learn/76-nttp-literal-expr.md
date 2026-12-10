# 76. 布尔/字符字面量作非类型模板实参：两道工序一起修

> 定位：`K<true + 1>` / `K<'A' + 1>` —— parser 的运算符前瞻与折叠器的输入面
> 必须同时覆盖 Bool / Char 两种字面量，缺一个就整条断。
> 读者：常量求值、模板实参解析的开发者。
> v2（2026-12-10）追加：折出的字面量必须带上 usual arithmetic conversions 的形态。
> 审法：先看断在哪一层，再看两处判据是不是同一条，最后看零漂移怎么保住的。
> 语义 oracle 为本机 clang++-18，起点来自 TODO.md O 组（2026-12-07 登记）。

## §0 定位与能力清单

| 写法 | clang | 修前 minicc | 修后 minicc |
|---|---|---|---|
| `K<true + 1>` | 2 | ❌ `use of undeclared identifier 'K'` | **2** |
| `K<'A' + 1>` | 66 | ❌ 同上 | **66** |
| `K<true && false>` | 0 | ❌ 同上 | **0** |
| `K<true ? 7 : 9>` | 7 | ❌ 同上 | **7** |
| `K<'b' - 'a'>` | 1 | ❌ 同上 | **1** |
| `K<true * 3 + 1>` | 4 | ❌ 同上 | **4** |
| `K<true>` / `K<'a'>` | 1 / 97 | ✅ 专用分支 | ✅ **同一条路，零漂移** |
| `A<4L + 1>`（`template<auto N>`） | long 5 | ❌ 折成 int 5，与 `A<5>` 撞同一实例 | **long 5**，两个实例 |
| `B<4L + 1>`（`template<int N>`） | 转换后 int 5 | ✅（结果偶然正确） | ✅ 转换后 int 5 |

## §1 理论背景

- **[conv.prom]/2,6**：`bool` 与 `char` 参与算术前先**整型提升**为 `int`。所以
  `true + 1` 的类型是 `int`、值是 2；`'A' + 1` 也是 `int`（66）。它们与 `4 + 1`
  在 [expr.const] 眼里是**同一种东西** —— 常量表达式。
- **[expr.const]**：常量表达式由 [expr] 的文法构造，允许的叶子包括整型字面量、
  字符字面量、布尔字面量。折叠器若只认整型字面量，就等于把常量表达式的定义
  私自缩窄了。
- **编译原理对应物**：这里是**两道独立工序**，任一道漏了都表现为同一条
  「未声明标识符」诊断 ——
  1. **语法层**：实参里 `true` 后面跟着 `+`，说明这一位不是裸字面量而是表达式。
     前瞻缺位 ⇒ 整个 `true` 被吃成一个实参 ⇒ `expect('>')` 失败 ⇒ 整条声明退回比较链。
  2. **求值层**：parser 放行后，折叠器遇到 `BoolLiteral` 节点没有分支 ⇒ 折不出来
     ⇒ 求值器报「不是常量表达式」。

  **只修一层都不可观测**：修语法不修求值，诊断从「未声明标识符」变成
  「不是常量表达式」，仍然是错的；修求值不修语法，那段代码根本执行不到。

## §2 设计决策

### 2.1 语法层：与整数字面量两支同款前瞻

```text
do {
    字面量分支（Minus+Int / Int / true|false / char）
      └─ 若【下一个 token 是表达式延续符】⇒ goto parseConstExprArg（整条当表达式）
    名字开头
      └─ 试探 parseType，停在 ','/'>' 才是类型（learn/75）
    其余
      └─ 常量表达式
}
```

修前只有 `-Int` 与 `Int` 两支带 `isExprContinuation` 前瞻，`true/false` 与 `char`
两支是光秃秃的字面量分支。补上前瞻后，四支的判据完全一致 —— **判据只有一条：
「后面还接着运算符吗」**。

### 2.2 求值层：折叠器的输入面收成一个函数

`foldNode` 的 Binary 分支原来写死：

```cpp
auto* li = (左->kind == NodeKind::IntLiteral) ? ... : nullptr;
auto* ri = (右->kind == NodeKind::IntLiteral) ? ... : nullptr;
if (li && ri) { ... }
```

改成取「数值」的统一入口，三种字面量并列：

```cpp
static std::optional<int64_t> literalValue(const ExprPtr& e) {
    switch (e->kind) {
        case NodeKind::IntLiteral:  return ... value;
        case NodeKind::BoolLiteral: return ... value ? 1 : 0;
        case NodeKind::CharLiteral: return ... value;
        default:                    return std::nullopt;
    }
}
```

**为什么只取数值、不在这里算形态**：`bool + int`、`char + int` 的结果都是 `int`
（[conv.prom]），此处不存在形态歧义；真正需要保留形态的是 `4L + 1` ⇒ `long`
（TODO O 组第 3 条），那是另一批 —— **这一批刻意不碰**，否则实例键会变、
基线要成批重刷。

### 2.3 折出的字面量带着形态走（[expr.arith.conv]）

折叠器造结果字面量时若只传值、不传形态，形态就退回「未标注 = int」。这在
`template<int N>` 下看不出来（形参类型写死，[temp.arg.nontype]/1 的值位转换
本来就会转成 int），但 `template<auto N>` 会把差异暴露成**实例身份**：

| 写法 | 折出的形态 | auto 反推 | 与 `A<5>` 的关系 |
|---|---|---|---|
| `A<4L + 1>` 修前 | 无（按 int） | int | **撞键，合并成一个实例** |
| `A<4L + 1>` 修后 | long | long | 两个实例（clang 同） |

`literalValue` 因此返回「值 + 形态」，Binary 分支按
`usualArithType` 取结果形态：bool/char/short 先提升为 int（[conv.prom]），
再在 long 家族与 int 两级里取宽者。一元负号不改形态（[expr.unary.op]/7），
故 `-4L` 仍是 long。

★ **这是「值一样、身份不同」的错误**：运行 rc 抓不到（5 还是 5），
只能靠日志里的推导类型或实例名观察 —— 突变 `folded-type-dropped` 就是
这么被抓住的。

### 2.4 裸字面量不动（零漂移）

`K<true>` / `K<'a'>` **没有**运算符跟随 ⇒ 前瞻不触发 ⇒ 仍走各自的专用分支
（`TemplateArg::ofValue(…, makeBool())` / `makeChar()`）。这是**必须**的：
- 裸 bool / char 实参的**形态**是 bool / char，Itanium 编码是 `Lb1E` / `Lc97E`，
  与 `Li1E` 不同；
- 一旦把它们也塞进表达式路径，形态会退成 int，几十份基线的实例名与日志全变。

单测 `BareLiteralStaysDedicatedBranch` 与集成用例的零漂移一起钉住这一条。

## §3 真实版多做了什么、为什么

- clang 没有「字面量专用分支」这种东西：`K<true>` 与 `K<true + 1>` 都走
  `ParseConstantExpressionInExprEvalContext`，形态由 `ExprConstant` 求值出的
  `APValue` + 表达式类型决定。本仓保留专用分支是因为「裸字面量的形态」在
  parser 层就要定下来（`TemplateArg::valueType` 要进实例键），早期就这样写，
  今天为它让路。
- clang 的 usual arithmetic conversions 在 `Sema::UsualArithmeticConversions` 里，
  折叠与求值共用；本仓折叠器只做 int64 试算，形态留给调用点 —— 所以
  `4L + 1` 至今退成 int（O 组第 3 条）。
- clang 的 `IntExprEvaluator` 对 `VisitBinaryOperator` 逐个 opcode 处理短路、
  溢出、浮点；本仓 `tryBinary` 是一张 switch 表，除零返回 nullopt（不折 UB）。

## §4 clang 源码对照表

| clang 源码位置 | 本实现位置与简化 |
|---|---|
| `clang/lib/Parse/ParseTemplate.cpp:ParseTemplateArgument`（所有实参走表达式，形态后定） | `parseTemplateArgumentList` 的字面量专用分支（保留形态语义） |
| `clang/lib/AST/ExprConstant.cpp:IntExprEvaluator::VisitBinaryOperator` | `ConstantFolder::foldNode` 的 Binary 分支 + `tryBinary` |
| `clang/lib/Sema/SemaExpr.cpp:Sema::UsualArithmeticConversions`（bool/char 提升） | 本批**不做形态推导**，只取数值；提升后的形态一律 int |
| `clang/lib/AST/ExprConstant.cpp:IntExprEvaluator`（各字面量求值） | `literalValue` |

以上锚点只用 rg 核实函数定义位置，不移植上游代码。

## §5 可复现实验命令

```bash
cmake -S . -B build-linux -DCMAKE_CXX_COMPILER_LAUNCHER=ccache -DCMAKE_C_COMPILER_LAUNCHER=ccache
cmake --build build-linux -j6 --target minicc unit_tests
./build-linux/unit_tests --gtest_filter='ConstFoldLiterals.*'
ctest --test-dir build-linux -j6
python3 tools/verify-nttp-literal-expr-mutations.py
./logdiff.sh diff

# 对拍（六形态合一，rc 应为 191）
clang++-18 -std=c++20 -w tests/tmpl/test_tmpl_82_nttp_char_bool_expr.cpp -o /tmp/c82 && /tmp/c82; echo $?
./build-linux/minicc tests/tmpl/test_tmpl_82_nttp_char_bool_expr.cpp -o /tmp/m82 && /tmp/m82; echo $?
```

| 验证 | 结果 |
|---|---|
| 新增单测 | `ConstFoldLiterals.*`：**7/7**（含两条形态用例） |
| 全量 ctest | 553/553（含模板 01..10 红线） |
| 集成 `tmpl_82`（六形态） | minicc 191 / clang 191 |
| 集成 `tmpl_83`（long 形态 + int 转换） | minicc 43 / clang 43 |
| 突变 4/4 | 单测全红 + 集成观测全红（见下） |
| 既有 205 份集成基线 | **逐字节零差异** |

突变清单（`tools/verify-nttp-literal-expr-mutations.py`）：

| 突变 | 单测 | 集成观测 |
|---|---|---|
| 布尔前瞻退场 | 红 | 诊断回落成 `use of undeclared identifier 'K'` |
| 布尔字面量取值取反 | 红 | 运行 rc 191 → **172** |
| 字符字面量取值整体 +1 | 红 | 运行 rc 191 → **193** |
| 折出的字面量丢掉形态 | 红 | `'N' := long` 从日志消失（★ 运行 rc 仍是 **43**，抓不到） |

★ 第一条的突变结果是「合法程序被拒」，运行 rc 无从谈起 —— 它的可观测行为
就是那条诊断，故用 `has-not` 模式（突变后该文案必须出现）。

## §6 关键过程 ASCII 图

```text
K<true + 1>

修前：
  parseTemplateArgumentList
    ├ 'true' 命中 KwTrue 分支 ⇒ 直接 ofValue(1, bool)，游标停在 '+'
    └ 循环看下一个是 '+' 不是 ',' ⇒ expect('>') 失败
        ⇒ 异常上抛 ⇒ 声明试探回退 ⇒ 整条 K<true + 1> k; 读成比较链
        ⇒ [ERROR] use of undeclared identifier 'K'

修后：
  parseTemplateArgumentList
    ├ 'true' 命中 KwTrue 分支，先看下一个 token = '+' ∈ isExprContinuation
    │   ⇒ goto parseConstExprArg（不消费 'true'）
    ├ parseExpression 读 true + 1
    └ TemplateArg{Integral, valueExpr = (true + 1)}
        ▼
  ConstantFolder::foldNode(Binary +)
    literalValue(true) = 1，literalValue(1) = 1
    tryBinary(Add, 1, 1) = 2 ⇒ IntLiteral(2)
        ▼
  [sema:targ] ⇒ 2 ⇒ Box<2>
```

## §7 边界与观测点

- **形态只分两级**（int / long 家族）：`unsigned long` 与 `long` 不做区分，
  真正的 usual arithmetic conversions 还有无符号优先级规则，未实现。
- **一元运算仍只认 IntLiteral**：`!true`、`-'a'` 不折（值对，只是没优化）。
- **短路常量消除未做**（O 组第 5 条）：`false && foo()` 仍保留右支。
- **以 `<`/`>` 开头的比较实参**（O 组第 7 条）：`K<'a' < 'b'>` 仍失败 ——
  `isExprContinuation` 刻意不含 `Less/Greater`（收尾 `>` 同 token），要比较得加括号。
- 日志观测点：`[parse:targ] ★ non-type argument (NTTP): constant expression '...'`、
  `[fold] ... → N`、`template arguments OK: Box<N>`；诊断观测点：
  `use of undeclared identifier`（回归信号）。

## 演进记录

| 日期 | 版本 | 变化 |
|---|---|---|
| 2026-12-10 | v1 | char/bool 字面量的运算符前瞻 + 折叠输入面三种字面量；5 单测、1 集成、3 突变；既有基线零漂移 |
| 2026-12-10 | v2 | 折出的字面量带 usual arithmetic conversions 的形态（`literalValue` 返回值+类型，`usualArithType` 取宽）；补 2 单测 + 1 集成 + 1 突变（O 组第 3 条） |
