# 77. 模板实参三处「写了但没人看」：空实参表 / 依赖表达式 / 跨层默认值

> 定位：`S<>` 的空实参表、`Buf<M + 1>` 与 `int a[N]` 里的表达式、内层
> `template<class A = T>` 的跨层默认值 —— 三处断点都**不是**替换写错了，
> 而是「信息在上一层已经存在，下一层根本不看」。
> 读者：模板实参解析、结构替换、实例化搬运的开发者。
> 审法：先看每处断在哪个判据上，再看三处为什么必须同批修，最后看静默错误怎么被抓住。
> 语义 oracle 为本机 clang++-18 -std=c++20。

## §0 定位与能力清单

| 写法 | clang | 修前 minicc | 修后 minicc |
|---|---|---|---|
| `S<>`（`template<class A = int>`） | ✅ | ❌ `'S' is a class template; provide template arguments` | **✅ 默认实参补齐** |
| `test<int>::test2<>` | ✅ | ❌ `no type named 'test2' in 'test_int'` | **✅ 成员类模板路径** |
| `Alias<>`（`template<class A = double> using Alias = S<A>`） | ✅ | ❌ `alias template 'Alias' expects 1 argument(s), got 0` | **✅ 别名解糖同样补默认实参** |
| `S<>`（形参无默认值） | 实参太少 | ❌ `no type named 'test2'`（诊断不指向根因） | **✅ `expects at least 1 argument(s)`** |
| `Buf<M + 1>`（`M := 3`） | `Buf<4>` | ❌ `non-type template argument is not a constant expression` | **✅ `Buf<4>`** |
| `int a[N]`（`N := 4`） | `int[4]` | ❌ `array size is not a constant expression` | **✅ `int[4]`** |
| `template<class A = T>`（嵌套） | `A := int` | ⚠️ 被上一条挡住，未暴露 | **✅ 外层实例化时固化** |

## §1 理论背景

- **[temp.arg.explicit]**：模板实参列表可以**为空**。`S<>` 是"模板 id，实参表由
  默认实参补齐"，裸 `S` 是"模板名，不是类型"—— 两者语义相反，但 `vector` 里都是空。
  **Empty ≠ Absent**，这条区别必须由结构承载，不能靠 `empty()` 反推。
- **[temp.param]/12**：默认实参可依赖**前面的**形参，而在嵌套模板里，"前面"可能
  属于**外层**：`template<class T> struct test { template<class A = T> class test2; };`
  的 `T` 属于外层。外层实例化的那一刻，`A` 的默认实参就该变成具体类型。
- **[temp.arg.nontype]**：非类型实参可以是**依赖表达式**（`Buf<M + 1>`）。它在
  替换期就应该被替换，求值留到实参表完整之后。
- **[dcl.array]**：数组尺寸同理 —— `int a[N]` 的 `N` 挂在 `Type::arraySizeExpr`
  （一个 `ExprPtr`）上，不是类型节点。
- **编译原理对应物**：一个类型的"树"其实有**两个坐标轴** ——
  类型骨架（`TypePtr` 递归）与挂在上面的表达式（`ExprPtr`）。
  `substituteType` 只沿第一个轴走，第二轴上的洞就成了静默缺口。
  三处断点的共同形状：

  ```
  解析期拿到的事实  ──►  语义期该看它的那一步  ──►  产物
    <0 argument(s)>        resolveType 判据          模板名 / 模板 id
    defaultArg = T         cloneTemplateParams        A = int / A = T(悬空)
    valueExpr = M+1        substituteType 值实参支    Buf<4> / Buf<M+1>
    arraySizeExpr = N      substituteType Array 支    int[4] / int[N]
  ```

## §2 设计决策

### 2.1 空实参表：加一条事实，不加一个占位符

`Type` 新增 `bool hasExplicitArgs`。parser 在 `parseTemplateArgumentList()` 的
每一个调用点之后置位 —— 空表也置。

备选方案是"parser 见到 `<>` 就预填一个空实参占位符"。否决理由：占位符会被
实参个数校验当成真实参，还要在每一个消费点识别它；标志是一条**单向的事实**，
消费方读它不需要猜。

判据切换只改"触发实例化"的几处（`resolveType` 的模板 id 分支、限定名分支、
CTAD 判据），不做 32 处 `templateArgs.empty()` 的全量替换 —— 打印、推导模式匹配
那些点用 `empty()` 本来也是对的。

### 2.2 表达式位：接现成的 `cloneExpr`

`cloneExpr(expr, subst)` **本来就会**做 NTTP 名替换（`VarExpr 'N' → IntLiteral 4`），
decltype 那一路一直在用。所以数组尺寸位与值实参位各接一行即可。

**别名模板**是同一判据的另一条路：`expandAliasTemplate` 的个数校验原本要求
"完全相等"，默认实参补齐只在类模板路径做过 —— `Alias<>` 报 `expects 1 argument(s), got 0`。
执行中一并修好：补齐后再校验，两条路的口径统一。

否决了"让常量折叠器认识模板形参名"：折叠器不该知道替换表，那是两个阶段的职责
混淆；而且折叠器认识 `N` 之后，内外层同名遮蔽会更糟（它连名字属于哪层都不知道）。

### 2.3 跨层默认实参：在外层固化，不回溯祖先

新增 `cloneTemplateParams`，在搬运内层模板（成员模板 / 成员类模板）时深拷贝
形参表，并把每一位的 `defaultArg` 按外层替换表过一遍：类型位走 `substituteType`，
值位走 `cloneExpr`。

否决了"内层实例化时回溯祖先形参表"：回溯需要"形参属于第几层"的深度信息，
而本仓形参**只有名字、没有层级**（这正是同名遮蔽缺口的同一根因），现阶段回溯必然出错。

### 2.4 为什么三处必须同批

不修 2.1 就走不到 2.3 —— 空 `<>` 在到达默认实参填充之前就被当成裸模板名拒收。
不修 2.3 则 2.1 修好之后立刻暴露「默认实参填了个悬空的 `T`」（字段宽度 0）。
三层堆在同一条观察链上，缺一环就有一段"修好了但看不见"。

## §3 真实版多做了什么、为什么

| 本实现 | clang 的做法 | 简化/差异 |
|---|---|---|
| `hasExplicitArgs` 布尔标志 | `S<>` 建成 `TemplateSpecializationType`（实参表可为空） | clang 用**不同 AST 节点**表达 Empty/Absent，本仓在同一节点上加一位；功能等价，少一套节点 |
| 判据三处切换 | `CheckTemplateArgumentList` 无条件按形参表补默认实参 | clang 不判"有没有写 `<>`"，因为写了就一定进了这个函数；本仓得先把"写过"这个事实带进函数 |
| `cloneTemplateParams` 深拷贝 + 替换 `defaultArg` | `TransformTemplateParameterList` 搬形参表时一并 transform | 本仓只替换**外层能替换的部分**，替换不了的原样保留等内层绑定 |
| 值实参 / 尺寸位接 `cloneExpr` | `TransformTemplateArgument` 后延迟求值；`ConstantArrayType` 在 `TransformType` 里 Rebuild | 同一思路；求值时机一致（表完整之后） |

## §4 clang 源码对照表

| clang 文件:函数 | 本实现位置 | 简化了什么 |
|---|---|---|
| `Sema/SemaTemplate.cpp:Sema::CheckTemplateArgumentList` | `semantic_analyzer.cpp:getOrInstantiateClass` 的默认实参填充 | clang 同时做转换/诊断；本仓只补默认值 |
| `Sema/SemaTemplateInstantiate.cpp:TreeTransform::TransformTemplateParameterList` | `template_instantiation.cpp:cloneTemplateParams` | 本仓只处理 `defaultArg`，内层签名（`innerParams`）浅拷贝 |
| `Sema/TreeTransform.h:TransformTemplateArgument` | `substituteType` 的值实参分支 | clang 支持任意常量表达式；本仓交给 `cloneExpr` + 折叠器 |
| `Sema/SemaTemplate.cpp:Sema::CheckTemplateIdType` | `semantic_analyzer.cpp:resolveType` 的模板 id 分支 | 判据换成 `hasExplicitArgs` |
| `Sema/SemaTemplateInstantiate.cpp:TransformType`（`ConstantArrayType`） | `substituteType` 的 Array 分支 | 本仓尺寸表达式与元素类型分别替换后重建 |

## §5 可复现实验命令

```bash
# 空实参表 + 跨层默认实参（rc 应为 70）
./build-linux/minicc tests/tmpl/test_tmpl_84_empty_template_args.cpp -o /tmp/t84 && /tmp/t84; echo $?
clang++-18 -std=c++20 tests/tmpl/test_tmpl_84_empty_template_args.cpp -o /tmp/t84c && /tmp/t84c; echo $?

# 依赖表达式实参 + 数组尺寸（rc 应为 136）
./build-linux/minicc tests/tmpl/test_tmpl_85_dependent_expr_args.cpp -o /tmp/t85 && /tmp/t85; echo $?
clang++-18 -std=c++20 tests/tmpl/test_tmpl_85_dependent_expr_args.cpp -o /tmp/t85c && /tmp/t85c; echo $?

# 单测
./build-linux/unit_tests --gtest_filter='EmptyTemplateArgs.*:DependentExprArgs.*'

# 突变验证（4/4 两侧必红）
python3 tools/verify-empty-template-args-mutations.py
```

观测点不止 rc —— 三个关键日志：

```
[sema:targ] ⤷ default argument filled: 'A' := int                    ← 空表补齐
[clone:tparam] default argument of 'A': T → int                       ← 跨层固化
[subst] ★ NTTP value substitution: VarExpr 'M' → IntLiteral 3         ← 值实参替换
[subst] ★ 数组尺寸表达式已替换（形参 → 实参）                          ← 尺寸位替换
```

## §6 关键过程 ASCII 图

空实参表的两种命运：

```
parser: 见到 '<' ⇒ parseTemplateArgumentList() ⇒ <0 argument(s)>
                                                      │
                                          ┌───────────┴───────────┐
                                   修前：templateArgs.empty()   修后：hasExplicitArgs
                                          │                       │
                                   当模板名 ⇒ 报错          当模板 id ⇒ 补默认实参
                                                          fullArgs = [Type:int]
                                                          ⇒ S_int 实例
```

跨层默认实参的两段：

```
外层实例化 test<int>
   │
   ├─ T := int（替换表）
   ├─ 成员类模板 test2 搬运
   │     └─ cloneTemplateParams：A 的 defaultArg `T`
   │           substituteType(T, {T:=int}) ⇒ int      ← [clone:tparam] T → int
   └─ 登记 test_int::test2，形参 A 的默认值已是 int

内层实例化 test<int>::test2<>
   │
   ├─ 空表 ⇒ 补默认实参：A := int（来自上面固化后的 defaultArg）
   └─ 字段 v 的类型 A ⇒ int（4 字节）
```

两个坐标轴：

```
Type(int)
 ├─ 骨架坐标：Pointer→pointee、Const→inner、Class→templateArgs[i].type
 │      ↑ substituteType 一直走这条
 └─ 表达式坐标：Array→arraySizeExpr、TemplateArg→valueExpr
        ↑ 修前没人走（静默缺口），修后接 cloneExpr
```

## §7 边界与观测点

- **没做**：内外层同名形参遮蔽（[temp.local]/1）的拒收 —— 需要"形参属于哪一层"的
  身份概念，另立一批；替换产物残留形参的自检；函数模板的空实参列表 `f<>()` 与
  `new S<>` 的表达式位置；外层部分绑定（`test<int, U>` 里 `A = U`）时不固化；
  模板模板形参位 `Wrap<Box<>>`。
- **静默错误的观测教训**：跨层默认实参不固化时，`test<int>::test2<>` 编译通过、
  字段却是"形参名当类型"（宽度 0）。值小的时候程序表现得完全正常 ——
  必须用越界值（本用例 2^32）把 long/int 的差别暴露成返回值差异，
  突变 `cross-layer-default-off` 正是靠它抓到 rc=100 的。
- **零漂移的钉子**：既有 206 份集成基线逐字节不变，因为 `hasExplicitArgs` 只在
  真的写过 `<` 时置位，既有程序的行为路径一条没动；新增的两份是 tmpl_84/85。

## 演进记录

| 日期 | 变更 |
|---|---|
| 2026-12-10 | 首批落地：`hasExplicitArgs` + 表达式位替换 + `cloneTemplateParams`；单测 7 例、集成 tmpl_84/85、突变 4/4 |
| 2026-12-10 | 同日追加：别名模板 `Alias<>` 的默认实参补齐（单测 8 例）；`toString` 区分 `S<>` 与 `S` |
