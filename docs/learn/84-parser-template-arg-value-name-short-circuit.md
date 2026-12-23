# 84. 模板实参的纯值名短路：Parser 先问名字表是类型还是变量

> 定位：用户指着 `parser.cpp:680`（现 `:691` 附近）问「解析 type 没有判断是不是
> var」；顺着把 Parser 分散的手写 `ScopeBit` 位测试收口成角色谓词（commit `40cfd3d`），
> 再把谓词接到模板实参的类型/表达式分界上。
> 读者：`parseTemplateArgumentList` 的维护者、解析期名字表的消费者。
> 审法：先看 `Box<a>` 修前走了哪条路、为什么值名分流拖到 Sema 才发生，
> 再看「纯值名」判据为什么不能只看 `Value` 位，最后看为什么依赖形参不短路。
> 语义 oracle 为本机 clang++-18 -std=c++20。

## §0 定位与能力清单

| 写法 | 修前 | 修后 |
|---|---|---|
| `const int a = 5; Box<a>` | `parseType` 建 `Class("a")` ⇒ parser 记 `(type) a`，Sema 在 NTTP 位用常量表重解 ⇒ 5 | parser 名字表判纯值名 ⇒ 直接走常量表达式分支，Sema 折叠 `valueExpr` ⇒ 5 |
| `Box<a + 1>` | 试探停在 `+` 回滚 ⇒ 表达式分支 | 同（短路条件也命中，结果一致） |
| `template<int N> struct S { Box<N> b; };` | 保持 `(type) N` 交替换期 | **不变**（依赖模板形参不短路） |
| `Wrap<f>`（f 函数模板，`Value\|Template`） | 模板名路径 | **不变**（非「纯值名」） |
| `Box<int>` / `Box<Box<int>>` | type-id 试探 | **不变** |
| `Box<q>`（未声明 q） | type-id 试探，Sema 报错 | **不变**（表里查不到，不短路） |

观测差异在日志路径与一条既有单测的契约：`test_tmpl_76` 一份基线有意刷新
（编译返回码、汇编、运行输出逐字节不变）。

## §1 理论背景

- **[temp.arg]p2**：模板实参中 type-id 与 expression 的歧义解为 type-id，
  前提是这一位能读成一条完整的 type-id；`a + 1` 读到 `a` 就断在 `+` 上，不是 type-id。
- **[temp.arg.nontype]/1**：`id-expression` 形式的常量实参（`Buf<k>`）。
- **clang 的解析路径**：`Parser::ParseTemplateArgument` 先
  `isCXXTypeId(TentativeCXXTypeIdContext::AsTemplateArgument)` 试探，
  不成再 `ParseConstantExpressionInExprEvalContext`；名字分类由其
  `Sema::ClassifyName` / `isTypeName`（作用域链）提供。clang 里表达式是兜底，
  类型是试探主路——但「明确是已声明的值名」时 type-id 试探在名字分类那步就会失败。
- **本仓修前病灶**：`parseType` 是纯语法入口，对任何标识符都建 `Class` 节点，
  不查名字表；`parseTemplateArgumentList` 只用「试探结束位置」判断能否成为
  类型实参。于是 `Box<a>` 停在 `>` 上被当成类型实参，Sema 的 NTTP 位再用
  `lookupConstValue` 把它重解回值——**同一个语义有两条产生路径，且 parser 绕了一圈**。
- **两层判据的分工**：名字角色判据（Parser 问名字表）负责「明确是值名 ⇒ 不必试
  type-id」的短路；语法试探判据（结束位置）负责其余形态。两者不是替代关系。

## §2 设计决策

### 2.1 名字角色谓词收口（commit `40cfd3d`）

Parser 上新增一组薄谓词，唯一实现层委托 `nameBits()`（→ Sema
`classifyParseQualified`，名字表仍是唯一事实源）：

```cpp
bool isDeclaredName(name) const;   // nameBits != 0
bool isTemplateName(name) const;   // Template 位
bool isValueName(name) const;      // Value 位
bool isValueOnlyName(name) const;  // nameBits == ScopeBit::Value（恰一位）
```

替换了三处各写各的位测试：`isTemplateNameHere`、`isTemplateNameInTemplateId`、
`parseStatement` 的裸名声明候选（`(bits & Value) == 0` → `!isValueName`）。

**为什么不做一个 `isTypeOrVar()` 布尔**：位掩码可叠加——类模板 `Type|Template`、
函数模板 `Value|Template`、命名空间 `Namespace`。压成二元布尔会丢掉
`Template`/`Namespace` 位，调用点仍需重新判位，等于没有收口。

### 2.2 模板实参的纯值名短路

`parseTemplateArgumentList` 的 else 分支在 type-id 试探前检查：

```cpp
if (check(TokenType::Identifier)
    && 后面不是 "::"
    && !lookupTemplateParam(current().text)
    && isValueOnlyName(current().text)) {
    parseConstExprArg();   // 直接按常量表达式解析（lambda）
}
```

- **为什么要求恰一位 `Value`**：`Box<f>` 的 `f` 若是函数模板登记为
  `Value | Template`，它可能是模板模板实参；短路成表达式会把模板名当值表达式。
- **为什么排除模板形参**：`template<int N> struct S { Box<N> b; };` 中 `N` 是
  依赖 NTTP，必须保持 `Class("N")` 类型节点交 `containsTemplateParam` 与替换引擎；
  Parser 求值不了依赖值。
- **为什么排除限定名**（后跟 `::`）：`current().text` 只是首段，限定名解析归
  `parseType` / Sema 的 `canonical`，不在 Parser 做逐段查找。

### 2.3 依赖实参、未知名字不短路

Sema 侧 `lookupConstValue` 重解仍保留：依赖形参、未知名字、别名模板实参循环都
还走它。本批只把「名字表明确说是值」的那条快路搬到 parser，不一刀删 Sema 兜底。

## §3 真实版多做了什么、为什么

| 本实现 | clang 的做法 | 简化/差异 |
|---|---|---|
| `isValueOnlyName` 短路已声明变量 | `isCXXTypeId` 试探时名字分类发现是值名 ⇒ 试探失败 ⇒ 表达式 | clang 没有独立的「纯值名」谓词，分类是试探的一部分 |
| 其余形态仍靠「试探结束位置」判 type-id | `TentativeParsingAction` + `isCXXTypeId` | 同思路，本仓试探粒度为 `TokenCheckpoint` |
| 依赖 NTTP `Buf<N>` 保持 Type 交替换期 | clang 在替换时 `Transform` 依赖表达式/类型 | 本仓没有表达式级模板实参替换，故不能提前转表达式 |

## §4 clang 源码对照表

| clang 文件:行:函数 | 本实现位置 | 简化了什么 |
|---|---|---|
| `clang/lib/Parse/ParseTemplate.cpp:1327 Parser::ParseTemplateArgument` | `src/parse/parser.cpp:parseTemplateArgumentList` 的 else 分支 | 以名字表谓词 + 结束符试探替代 `isCXXTypeId` 的完整 type-id 文法 |
| `clang/lib/Sema/SemaExpr.cpp:Sema::ClassifyName` / `Sema::isTypeName` | `Parser::isValueOnlyName` → `SemanticAnalyzer::classifyParseQualified` | 本仓返回 `ScopeBit` 位掩码，不返回 `Decl*` |
| `clang/lib/Parse/ParseTemplate.cpp:ParseConstantExpressionInExprEvalContext` | `parseConstExprArg:` 标签 + `parseExpression` | 解析与求值分离（求值在 Sema 折叠器） |
| `clang/lib/Sema/SemaTemplate.cpp` NTTP 检查 | `getOrInstantiateClass` 的 `evaluateIntegral` + `常量表达式实参求值` 日志 | 本仓在实例化前归一化 `valueExpr` |

## §5 可复现实验命令

```bash
# 单测（7 例，含纯值名短路契约 BareValueNameBecomesValueArg）
./build-linux/unit_tests --gtest_filter='TemplateArgExpression.*'

# 全量回归
ctest --test-dir build-linux --output-on-failure

# 日志基线对比（先 ./build.sh 重建根目录 ./minicc）
./build.sh && ./logdiff.sh diff

# 集成探针（值名 / 带运算符 / 依赖形参）
./minicc tests/tmpl/test_tmpl_76_nttp_const_var.cpp -o /tmp/t76 && /tmp/t76; echo $?
./minicc tests/tmpl/test_tmpl_80_nttp_expr_name_forms.cpp -o /tmp/t80 && /tmp/t80; echo $?
```

关键日志形状（`const int a = 5; Box<a> g;`）：

```text
  [parse:targ] ★ non-type argument (NTTP): constant expression 'a' （求值推迟到语义期）
  [parse:targ] ★ template argument list: <1 argument(s)> — (value) <constant expression>
  [fold] a → 5 （常量传播：编译期常量表命中）
  [sema:targ] ⤷ 常量表达式实参求值（[temp.arg.nontype]/1）：<expr> ⇒ 5（int）
```

## §6 关键过程 ASCII 图

修前（值名被先当类型，Sema 兜底重解）：

```text
Box<a>
  │ else 分支
  ▼
TokenCheckpoint { parseType() ⇒ Class("a")，停在 '>' ⇒ isTypeArg = true }
  │ parser 记 (type) a
  ▼
Sema resolveType：第 1 位形参是 NTTP
  │ lookupConstValue("a") ⇒ 5
  ▼
TemplateArg::ofValue(5) ⇒ Box<5>
```

修后（纯值名在 parser 就分流）：

```text
Box<a>
  │ isValueOnlyName("a") == ScopeBit::Value 且非形参/非限定
  ▼
parseConstExprArg ⇒ parseExpression() ⇒ Var(a)
  │ parser 记 (value) <constant expression>
  ▼
getOrInstantiateClass：evaluateIntegral(Var(a))
  │ [fold] a → 5（常量表命中）
  ▼
TemplateArg::ofValue(5) ⇒ Box<5>
```

## §7 边界与观测点

- **Out of Scope**：依赖模板形参的实参替换（`Box<N>` 仍走旧路）；Sema 侧
  `lookupConstValue` 重解的整体删除；限定值名（`N::k`）的 Parser 短路；
  非整型 NTTP 的常量表达式求值。
- **契约变更**：单测 `TemplateArgExpression.BareNameStaysTypeArgThenResolvedBySema`
  改名为 `BareValueNameBecomesValueArg`，期望从 `(type) a` 改为 `(value)` +
  Sema 折叠 ⇒ 5。
- **基线账**：集成 219 份中只有 `test_tmpl_76_nttp_const_var` 一份行为日志有意漂移
  （编译返回码、汇编、运行输出不变），已刷新基线；`test_tmpl_76` / `test_tmpl_80`
  的测试文件头注释随契约更新，其 `[pp] [src-line]` 源行日志同步刷新（非行为变化）。
  其余用例逐字节零漂移。单测名单 `_unit_cases.txt` 随用例改名更新；全量 ctest **602/602**。
- **突变观测**：把短路条件退场（恢复「裸名一律先试 type-id」），
  `BareValueNameBecomesValueArg` 即红（期望 `(value)` 实参却得到 `(type) a`）；
  本批验证过程中已实测该红。

## 演进记录

| 日期 | 变更 |
|---|---|
| 2026-12-23 | 谓词收口 `isDeclaredName / isTemplateName / isValueName` 替换三处位测试（行为零漂移，commit `40cfd3d`）；新增 `isValueOnlyName` 接入 `parseTemplateArgumentList` 纯值名短路；单测契约改写 1 例，集成基线刷新 1 份（`test_tmpl_76`） |
