# 85. Parser 协作者收口：表达式判定、模板默认实参与数组 type-id

> 定位：用户带 `src/parse/parser.cpp:242 / 613 / 1152 / 1179` 四处来问
> 「是不是可以统一成一个方法」「整体面向对象一点：解析表达式就是解析表达式，
> 判定是否表达式就是判定，不要散落手写、而且都不完整」。
> 读者：维护 Parser 模板实参 / 默认实参 / 数组声明符的开发者。
> 审法：先看旧实现的四张手写白名单各漏了什么，再看五个协作者各自只答哪一件事，
> 最后看默认实参为什么必须在 Sema 分层物化。
> 语义 oracle 为本机 `clang++-18 -std=c++20`。

## §0 定位与能力清单

| 写法 | 修前 | 修后 |
|---|---|---|
| `using A = int[3];` / `typedef int A[3];` | `parseType()` 后没有数组后缀入口 ⇒ 别名是 `int`，`[3]` 留在 `;` 前报错 | `TypeIdParser::parseTypeId()` 统一类型核 + 数组后缀 |
| `Box<int[3]>` | 模板实参 type-id 试探调用 `parseType()` ⇒ 停在 `[` 不认 | type-id 试探同走 `parseTypeId()` |
| `void f(int p[3])` | 形参类型只 `parseType()`，数组后缀丢 | 形参表先 type-id 后名字后缀，两形态都接 `TypeIdParser` |
| `template<class T = int[2]>` | `parseType()` 丢数组 | 默认实参按 kind 走 `parseTypeId()` |
| `template<int N = 1 + 2>` | 按首 Token 命中 `IntLiteral` 后只吃 `1`，`+` 处 `expect('>')` 失败 | `parseDefault(NonType)` 交 `parseValueArgument` 完整表达式解析，Sema 折叠 ⇒ 3 |
| `template<int N = int>` | 掉进最后 `else parseType()`，静默记成**类型默认值** | 非类型位直接走表达式 ⇒ `Unexpected token 'int' in expression` |
| `template<int M=3, int N=M+1>` | 无表达式求值，默认 N 留下依赖名 | `materializeDefaultArgument` 前序绑定替换 + 折叠 ⇒ N=4 |
| `template<long L=4L, auto K=L+1>` | auto 依赖值若直接克隆会退化成 `int` | `substituteExpr(..., preserveValueTypes=true)` 保留 long ⇒ K=5（long） |
| `K<true < false>` / `L<'a' < 'b'>` | `isExprContinuation` 刻意不含 `<`/`>` ⇒ 露字面量专用分支 ⇒ 表达式截断 | 统一交给 `ExpressionParser`，模板实参用 `m_stopAtGreater` 只停裸 `>` |
| `Buf<4>`（裸字面量） | `ofValue(4,int)` + 专用日志 | **不变**（按消费后 AST 与 token 跨度仍走 `ofValue` 专用分支） |
| `Buf<2+2>` / `Buf<-3+10>` / 模板实参纯值名 | 旧路径 | **不变**（新入口产出同形 `valueExpr` + 同文字日志） |

既有 219 份集成基线**逐字节零漂移**；新增 3 份基线（正例 89、错误用例 90/91）。

## §1 理论背景

- **[temp.arg]/2**：模板实参里 type-id 与 expression 的歧义解为 type-id，前提是这一位
  能完整读成 type-id；否则按表达式重解析。clang 的路径：
  `Parser::ParseTemplateArgument` 先做 `isCXXTypeId(AsTemplateArgument)` 试探，失败再
  `ParseConstantExpressionInExprEvalContext` —— **表达式是兜底，不是首 Token 白名单**。
- **[temp.param]/12**：默认模板实参属于形参声明；其种类由形参种类决定（类型形参收
  type-id，非类型形参收常量表达式，模板形参收 template-name）。使用点省略实参时，
  按前序已绑定实参替换依赖名，再求值/校验，且只在需要时物化。
  clang 对照：`Parser::ParseTemplateParameter` 解析形参默认值；
  `Sema::CheckTemplateArgumentList` / `SubstDefaultTemplateArgumentIfAvailable`
  在使用点补齐并做 `CheckTemplateArgument` 的转换/窄化检查。
- **[dcl.array]**：`[N]` 是**声明符后缀**，不是类型说明符的一部分。clang 的
  `Parser::ParseTypeName` 与 `Parser::ParseDeclaratorInternal` / `ParseBracketDeclarator`
  共用声明符后缀规则：纯类型位置（模板实参、默认类型、别名）走抽象声明符；
  `int a[3]` 则在名字之后收后缀。本仓因此把 `parseType()` 保持为「类型核」，
  数组由 `TypeIdParser` 作为**同一后缀规则的两个调用时机**接入（`parseTypeId()` 与
  `parseArraySuffix(base)`）。

## §2 设计决策

### 2.1 五个协作者，各自只答一件事

旧实现把「试探事务」「名字角色位测试」「字面量解码」「类型 id 前缀」「模板实参
分界」散在调用点手写，导致同类问题在四处各漏一部分。收口为 `Parser` 的五个
私有嵌套协作者（实现在 `src/parse/parser.cpp` 顶部，头文件只前向声明）：

| 协作者 | 唯一职责 | 旧实现散落点 |
|---|---|---|
| `ParseProbe` | 试探事务：`tryParse` 成功才 commit；`lookahead` 纯前瞻永远回卷 | 4 处 `TokenCheckpoint` + `try/catch` 手写块 |
| `NameClassifier` | 读 Sema 活作用域位与模板形参帧：`isDeclared/isTemplate/isValue/isValueOnly/templateParam` | Parser 上四个薄谓词与多处裸位测试 |
| `LiteralReader` | `Int/Bool/Char` 字面量 → `(value, TypePtr)` 单点解码 | `parsePrimaryExpr` 三支 + 模板实参两支 + 默认实参四支各解一次 |
| `TypeIdParser` | `parseTypeId()` = 类型核 + 抽象数组后缀；`parseArraySuffix(base)` = 名字后缀/形参后缀 | 全局/字段/局部三处 `parseArrayDeclaratorSuffix`，其余纯类型位置没有 |
| `TemplateArgumentParser` | 模板实参列表、单实参类型/表达式分界、按 kind 的默认实参 | `parseTemplateArgumentList` 的四个首 Token 白名单 + `isExprContinuation`；默认实参四支猜测 |

**为什么不把判定压成 `isTypeOrVar` 布尔**：`ScopeBit` 可叠加（`Value|Template`
是函数模板、`Type|Template` 是类模板、`Namespace` 是命名空间），调用点需要的是
按位谓词而不是丢失维度的单一布尔。

**`ParseProbe::lookahead` 与 `tryParse` 的契约区别**：函数/成员声明符前瞻是纯窥探
（调用方随后重新真正解析），成功也必须回卷游标与试探日志；模板实参 type-id 与语句
声明试探成功时要把「已经解析掉的前缀」提交给后续解析，因此走 `tryParse`。
本轮首次迁移时误把函数前瞻接到 `tryParse`，成功提交后游标停在 `(`，立刻触发
`Expected type name` —— 这条教训留在 `ParseProbe` 两个入口的注释里。

### 2.2 值实参：先交给表达式解析器，再按「消费后的结果」归档

`TemplateArgumentParser::parseValueArgument` 的流程：

1. 保存 `m_stopAtGreater` 并置 `true`（裸 `>` 是实参表收尾；括号内会自行临时清零）。
2. 推入一个临时日志缓冲，调用 `ExpressionParser` 的 `parseExpression()`；
   失败时弹缓冲、恢复标志再抛出。
3. 检查**token 跨度 + AST 形态**：
   - 1 个 token 且是 `IntLiteral` / `KwTrue|KwFalse` / `CharLiteral` ⇒ 仍构造
     `TemplateArg::ofValue(value, shape)`，并输出旧专用日志；临时表达式日志丢弃，
     保持裸字符实参没有额外 `[parse:literal]` 行；
   - 2 个 token 且 `- IntLiteral` 且 AST 是 `Unary(Neg, IntLiteral)` ⇒ `ofValue`，
     保留旧 negative integer 日志；
   - 其余 ⇒ 冲刷临时日志、输出 `constant expression '<src>'（求值推迟到语义期）`，
     返回 `Integral + valueExpr`。

这样比较/三元/算术/括号表达式全部由表达式解析器统一支持（`K<true < false>`、
`L<'a' < 'b'>` 可过），裸字面量又保持原有形态（bool/char/long）与日志逐字节不变。

### 2.3 type-id 试探与纯值名短路

`parseArgument()`：若当前是 `Identifier`、后面不是 `::`、不是模板形参、且
`NameClassifier::isValueOnly` ⇒ 直接走 `parseValueArgument`（保留 learn/84 的纯值名
短路）；否则用 `ParseProbe::tryParse` 整条 `TypeIdParser::parseTypeId()`，只有停在
`,` / `>` 才认作类型实参并提交；不是则回卷交给 `parseValueArgument` 兜底。

### 2.4 默认实参按 `TemplateParamKind` 分流，Sema 统一物化

Parser 侧 `parseDefault(kind)` 只做语法：
`Type → TypeIdParser::parseTypeId + ofType`、
`NonType → parseValueArgument(false)`（默认值旧路径没有 `[parse:targ]` 行）、
`Template → Identifier(::Identifier)* + ofTemplate`。

Sema 侧新增两个单点：

- `foldValueArgument(TemplateArg&)`：把 `valueExpr` 折叠为 `value/valueType` 并清空
  `valueExpr`，显式实参与默认实参复用同一出口与日志。
- `materializeDefaultArgument(param, prior, reason)`：按 kind 物化一个默认实参 ——
  类型实参对前序绑定跑 `substituteType`；值实参先对依赖表达式跑
  `TemplateInstantiator::substituteExpr(expr, prior, /*preserveValueTypes=*/true)`
  （`cloneExpr` 的 NTTP 名替换保留 `valueType` 形态，否则 `template<long L, auto K=L+1>`
  会把 long 退化成 int），再 `foldValueArgument` 折叠，最后按形参类型做
  `auto` 反推 / 可表示性窄化检查 / 形态归一。失败返回 `nullopt + reason`，由类模板
  路径报硬错误、别名模板路径走 `Sfinae::fail`。

类模板 `getOrInstantiateClass` 与别名模板 `expandAliasTemplate` 的默认补齐都改调它，
不再各写一份「只处理 `isType()`」的旧代码。

### 2.5 Driver Phase 4 演示的配套边界

Phase 4 的自动演示只给「单位类型形参 / 单个 NTTP / 两位混合」构造固定实参。
`template<int M=3, int N=M+1>` 这类**多位全是值形参**的模板没有合理的固定演示值，
新增一个跳过分支（与模板模板形参同款：`instantiation is use-site driven`），
避免演示器拿类型去填 NTTP 槽。

## §3 真实版多做了什么、为什么

| 本实现 | clang 的做法 | 简化/差异 |
|---|---|---|
| `ParseProbe`（TokenCheckpoint 事务：tryParse/lookahead） | `TentativeParsingAction` + `Parser::TryParse` 家族 | 本仓试探粒度为游标 + 日志缓冲，不做完整 token 预处理快照 |
| `parseValueArgument` 先用 `ExpressionParser` 再按跨度归档 | `ParseTemplateArgument` 先 `isCXXTypeId` 试探，失败 `ParseConstantExpressionInExprEvalContext` | 本仓先表达式再判别裸字面量，保证语法入口只有 `ExpressionParser` 一份；裸字面量仍保留专用 `ofValue` 以保形态与日志 |
| `TypeIdParser` 在纯类型位与命名声明位两处调用同一后缀 | `ParseTypeName`（抽象声明符）/ `ParseDeclaratorInternal` + `ParseBracketDeclarator` | 本仓声明符只支持 `* & && const` 与数组后缀，简化了完整 declarator 文法与多维语义 |
| `materializeDefaultArgument` 在 Sema 使用点替换/折叠 | `SubstDefaultTemplateArgumentIfAvailable` + `CheckTemplateArgument` | 本仓只支持整型 `auto` 家族 NTTP；默认表达式常量求值沿用 `ConstantFolder` 子集 |
| 默认实参实参校验复用 `foldValueArgument` + 单点窄化/形态归一 | `CheckTemplateArgument` 的转换序列与 `APValue` 求值 | 不做完整转换等级，只做整数可表示性检查与形态归一 |

## §4 clang 源码对照表

| clang 文件:函数 | 本实现位置 | 简化了什么 |
|---|---|---|
| `clang/lib/Parse/ParseTemplate.cpp:1327 Parser::ParseTemplateArgument` | `Parser::TemplateArgumentParser::parseArgument / parseValueArgument` | 以 `TypeIdParser` 试探 + 表达式兜底替代 `isCXXTypeId` 的完整 type-id 文法 |
| `clang/lib/Parse/ParseTemplate.cpp:1378 Parser::ParseTemplateArgumentList` | `Parser::TemplateArgumentParser::parseList` | 保留本仓 `[parse:targ]` 中文日志与 `(value)/(type)` 清单 |
| `clang/lib/Parse/ParseTemplate.cpp:467 Parser::ParseTemplateParameter` | `Parser::parseTemplateParameterList` 的 `match(Assign)` 段 + `parseDefault(kind)` | 只支持整型/auto 非类型与模板名默认值；类型默认值支持数组后缀 |
| `clang/lib/Parse/ParseDecl.cpp:45 Parser::ParseTypeName` | `Parser::TypeIdParser::parseTypeId` | 类型核沿用本仓 `parseType()`，数组后缀只收 `[expr]` 一维循环 |
| `clang/lib/Parse/ParseDecl.cpp:7884 Parser::ParseBracketDeclarator` | `Parser::TypeIdParser::parseArraySuffix` | 不处理变长数组/未知界数组/函数声明符嵌套 |
| `clang/lib/Sema/SemaTemplate.cpp:5476 Sema::SubstDefaultTemplateArgumentIfAvailable` | `SemanticAnalyzer::materializeDefaultArgument` | 只做前序实参单层替换，不做多层模板参数列表合成 |
| `clang/lib/Sema/SemaTemplate.cpp:5553 Sema::CheckTemplateArgument` | `SemanticAnalyzer::foldValueArgument` + 默认实参窄化检查 | 常量表达式求值子集与整型形态归一，无完整转换等级 |

## §5 可复现实验命令

```bash
# 新单测（14 例：默认实参 11 + 模板实参表达式 2 + 数组 type-id 1）
./build-linux/unit_tests \
  --gtest_filter='TemplateDefaultArgument.*:TemplateArgumentExpression.*:ArrayTypeId.*'

# 全量回归
ctest --test-dir build-linux --output-on-failure -j6     # 619/619

# 日志基线对比（先重建根目录 minicc）
./build.sh && ./logdiff.sh diff                          # 既有 219 份零漂移

# 集成正例与错误用例（源码 oracle 双对拍）
clang++-18 -std=c++20 tests/tmpl/test_tmpl_89_parser_defaults_arrays.cpp \
  -o /tmp/t89c && /tmp/t89c; echo $?                      # 255
./minicc tests/tmpl/test_tmpl_89_parser_defaults_arrays.cpp \
  -o /tmp/t89m && /tmp/t89m; echo $?                      # 255
./minicc tests/tmpl/test_tmpl_90_error_default_kind.cpp -o /tmp/t90; echo $?   # 1
./minicc tests/tmpl/test_tmpl_91_error_default_not_const.cpp -o /tmp/t91; echo $? # 1
```

默认实参折叠的关键日志：

```text
template<int M = 3, int N = M + 1>
  [parse:template]   ★ default template argument: 'M' = 3
  [parse:template]   ★ default template argument: 'N' = <constant expression>
  [sema:targ] ⤷ default argument filled: 'M' := 3
  [fold] (3 + 1) → 4
  [sema:targ] ⤷ 常量表达式实参求值（[temp.arg.nontype]/1）：<expr> ⇒ 4（int）
  [sema:targ] ⤷ default argument filled: 'N' := 4
```

## §6 关键过程 ASCII 图

### 6.1 模板实参的统一决策入口

```text
parseTemplateArgumentList()
  └─ TemplateArgumentParser::parseArgument()
       ├─ Identifier + 非 :: + 非形参 + isValueOnly ──▶ parseValueArgument()
       └─ ParseProbe::tryParse(TypeIdParser::parseTypeId())
             ├─ 停止在 ',' / '>' ──▶ commit ⇒ ofType(type)
             └─ 其他/异常 ──▶ 回卷 ⇒ parseValueArgument()
                                 ├─ ExpressionParser::parseExpression()
                                 ├─ 1 token 字面量 / 2 token -IntLiteral ──▶ ofValue
                                 └─ 其他 ──▶ Integral + valueExpr（Sema 折叠）
```

### 6.2 默认实参物化（类模板 / 别名模板共用）

```text
template<int M = 3, int N = M + 1> ; A<> a
                 │
                 ▼
getOrInstantiateClass：缺位循环
  prior = { M := ofValue(3) }
  materializeDefaultArgument(N, prior)
    ├─ substituteExpr(Var M + 1, prior, preserveValueTypes=true)
    │     └─ Var M → IntLiteral(3, int)
    ├─ foldValueArgument ⇒ [fold] (3 + 1) → 4 ; valueExpr = nullptr
    └─ 按 int 形参归一形态 ⇒ ofValue(4, int)
  fullArgs = [3, 4] ──▶ selectClassTemplate / instantiate
```

### 6.3 数组 type-id 的两个调用时机

```text
TypeIdParser
  ├─ parseTypeId()        = parseArraySuffix(parseType())
  │     ├─ 模板实参 type-id 试探       Box<int[3]>
  │     ├─ using / typedef 右侧        using A = int[3];
  │     ├─ 默认类型实参                template<class T = int[2]>
  │     └─ 形参类型核                  void f(int p[3])
  └─ parseArraySuffix(base)  在声明名之后
        ├─ 全局变量 int a[3];
        ├─ 局部变量 / 字段 / static 成员
        └─ 形参名后 p[3]
```

## §7 边界与观测点

- **Out of Scope**：函数返回数组 / 数组引用 / 多维声明的指针含义等完整 declarator；
  非整型 NTTP（浮点、枚举、字面量类）默认表达式；模板模板形参的默认值只接受
  `Identifier(::Identifier)*` 模板名，不支持默认 template-id/包；别名模板显式实参
  `A<1+2>` 仍走旧「解糖后再由类模板实例化折叠」路径（既有 `test_tmpl_76` 基线
  保持逐字节不变）；默认实参的缓存键仍按显式实参列表计算（既有边界）。
- **契约/基线账**：新单测 `tests/unit/test_parser_collaborators.cpp` 14 例；新增集成
  正例 `test_tmpl_89_parser_defaults_arrays`（rc=255，clang 双对拍）与错误用例
  `test_tmpl_90_error_default_kind`（rc=1）/`test_tmpl_91_error_default_not_const`
  （rc=1）。既有 219 份基线**逐字节零漂移**；集成基线 219 → 222；全量 ctest
  **602 → 619**。
- **观测点**：默认实参折叠看 `[fold]` + `常量表达式实参求值` + `default argument
  filled`；数组 type-id 看 `[parse:targ]` 的 `(type) int[<expr>]` 与 Sema 字段类型
  `int[3]`；比较表达式实参看 `constant expression 'true < false'` 与 `[fold] ('a'
  < 'b') → 1`。

## 演进记录

| 日期 | 变更 |
|---|---|
| 2026-12-23 | Parser 五个协作者收口（`ParseProbe` / `NameClassifier` / `LiteralReader` / `TypeIdParser` / `TemplateArgumentParser`）；模板默认实参按 kind 分流 + Sema `materializeDefaultArgument` 折叠/校验；数组 type-id 接入纯类型位；新增单测 14 例、集成 3 份，既有 219 份基线零漂移 |
