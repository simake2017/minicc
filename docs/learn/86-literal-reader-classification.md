# 86. 字面量形态判定收口：LiteralReader 统一回答，TemplateArgumentParser 只做策略

> 定位：在 learn/85 收口五个 Parser 协作者之后，`parseValueArgument()` 仍按 token
> 跨度逐个 `static_cast` AST 节点判定裸字面量；本轮把「字面量长什么样」的唯一
> 答案收回 `LiteralReader`，`TemplateArgumentParser` 只负责日志策略与
> `ofValue` / `valueExpr` 分流。
> 语义 oracle：`clang++-18 -std=c++20`。

## §1 理论背景

- **模板值实参的两条出口**（[temp.arg.nontype]/1）：裸字面量可以直接以值形态进入
  `TemplateArg`（保留 int / long / bool / char 形态），其他表达式则作为
  `valueExpr` 延迟到 Sema 常量折叠（[expr.const]）。
- **Parser 职责边界**：`parseExpression()` 只负责语法 → AST，不应知道模板实参；
  `TemplateArgumentParser` 只做 type-id / 表达式分支与日志策略；字面量的值、类型、
  原文形态由 `LiteralReader` 统一回答。
- **clang 对照**：`Parser::ParseTemplateArgument` 只做 type-id 试探与表达式兜底；
  字面量值与类型在 `Sema` 的 `ExprConstant` / `APValue` 中统一求值。本仓把这份
  字面量事实收在 `LiteralReader`，等价于把「值怎么算」从调用方散点中抽出。

## §2 设计决策

`LiteralReader` 新增 `Form` 与两个入口：

| 入口 | 回答什么 | 调用方 |
|---|---|---|
| `tryRead(Token)` | 单个 token → Value（表达式主路径） | `parsePrimaryExpr` |
| `classifyAst(ExprPtr)` | AST 顶层形态 → Form（不递归下钻） | 内部与可观测测试 |
| `classifyWritten(ExprPtr, tokens, n)` | AST 形态 + token 跨度是否为裸写法 | `parseValueArgument` |

`Form` 携带 `kind / value / type / rawText`；字符字面量的 `rawText` 用于保留旧
`[parse:targ]` 日志的转义输出。`TemplateArgumentParser` 仍负责模板实参日志格式，
不把模板知识塞进 `LiteralReader`。

```text
parseExpression() -> ExprPtr
          |
          v
LiteralReader::classifyWritten(expr, tokenSpan)
   |-- Int/Bool/Char/NegInt -> TemplateArgumentParser 打 [parse:targ] -> ofValue
   |-- nullopt              -> 冲刷表达式日志 -> valueExpr（Sema 折叠）
```

## §3 判定规则

| 源码写法 | token 数 | AST 顶层 | 结论 |
|---|---|---|---|
| `4` / `4L` | 1 | `IntLiteral` | 裸整数字面量，保留形态 |
| `true` / `false` | 1 | `BoolLiteral` | 裸布尔字面量 |
| `'a'` | 1 | `CharLiteral` | 裸字符字面量；不输出 `[parse:literal]` |
| `-4` / `-4L` | 2 | `Unary(Neg, IntLiteral)` | 负整数字面量 |
| `(4)` | 3 | `IntLiteral`（括号被剥） | 普通表达式（token 跨度不是裸写法） |
| `1 + 2` | 3 | `Binary` | 普通表达式，交 Sema 折叠 |

## §4 实验与验证

```bash
cmake --build build-linux -j6
ctest --test-dir build-linux --output-on-failure
./build.sh && ./logdiff.sh diff
```

- 新增 `TemplateArgumentExpression.LiteralClassificationKeepsWrittenForm`：
  `Buf<-4L>` 走 `negative integer -4 (形态 long)`；`Buf<(4)>` 走
  `constant expression '( 4 )'`，钉住「括号不误收进专用形态」。
- 全量 ctest 620/620；集成 222 份逐字节零漂移（新增单测不改变集成基线行为）。

## §5 边界

- 不做递归 AST 求值；`1 + 2` 一律交 Sema 常量折叠，避免 Parser 与 `ConstantFolder`
  形成两套求值器。
- 不引入 `parseExpression` 事件钩子；`parseExpression` 仍只解析表达式。
- `+1` 目前按普通表达式/未支持的一元加号处理边界，未纳入裸字面量形态。
