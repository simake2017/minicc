# 78. 成员调用的两条判据：对象类型归一 + 调用点实参个数

> 定位：`std::declval<T>().begin()` 这条探测式表达式，在"对象是 `T&&`"与
> "类里只有 `int begin(int)`"两个条件下答错。两处断点**都不是**查找算法写错了，
> 而是调用入口的两条前置判据各缺一半。
> 读者：成员访问/成员调用、decltype 探测、SFINAE 的实现者。
> 审法：先看两条判据各自缺什么，再看它们为什么必须同批，最后看为什么这批复用
> 日志形状而不是 rc 做突变观测。
> 语义 oracle 为本机 clang++-18 -std=c++20。

## §0 定位与能力清单

| 写法 | clang | 修前 minicc | 修后 minicc |
|---|---|---|---|
| `declval<Container>().begin()`（`begin()` 零参） | 走类作用域判决 | 掉进"按 callee 类型"兜底 | **主路 `[class-scoped member call]`** |
| `declval<OnlyInt>().begin()`（只有 `begin(int)`） | 替换失败 | ⚠️ 探测成功（假阳性） | **替换失败 → SFINAE 软失败** |
| `declval<NoArgAt>().at(0)`（只有 `at()`） | 替换失败 | ⚠️ 假阳性 | **替换失败** |
| `const Counter c; c.get()` | 主路 | 掉兜底（const 没剥） | **主路** |
| `Base b; b.f(7)`（`f()` 虚 + `f(int)` 非虚） | 选 `f(int)` | 日志按首命中打成 `(method, virtual)` | **`(method)`** |

## §1 理论背景

- **[expr.ref]**：成员访问 `E1.E2` 里，`E1` 的类型要先归一 —— 指针剥一层、
  引用剥一层、顶层 const 剥掉，剩下的必须是**类类型**才能进类作用域查找。
  本仓的 `Type` 节点把引用/const 都**保留在类型树上**（`T&`、`const T` 是节点），
  所以这一步必须显式做；clang 里 [expr.type]/1 规定表达式类型**从不带引用**，
  它没有这一步。
- **[over.match.funcs]/1 + [over.match.viable]**：候选可行性第一步是形参个数 ——
  "有同名成员"与"能以这么多实参调用"是两回事。`int begin(int)` 对
  `x.begin()`（零实参）不可行，替换必须失败。
- **[temp.deduct]/8**：这种失败发生在直接上下文里，是 SFINAE 软失败，
  不是编译错误 —— 所以探测型 `decltype` 才能拿它当"有没有"的答案。
- **编译原理对应物**：成员调用要过两道闸，闸在**不同的层**上：

  ```
  E1 的类型 ─► ① 归一（ptr/ref/const 剥掉）─► 类名 ─► ② 候选集按实参个数筛 ─► 命中
                ↑ 修复前只剥 ptr                    ↑ 修复前只在主路有（argTypes），
                ↓ 落空 ⇒ 掉进兜底路径                 兜底路径按裸名首命中
  ```

## §2 设计决策

### 2.1 对象归一：三步写到调用入口，不另设函数

`memberCallClass` 的推导原本只做 `isPointer()` 一步，补成三步：

```cpp
if (objType && objType->isPointer())   objType = objType->pointeeType;
if (objType && objType->isReference()) objType = objType->referencedType;
if (objType && objType->isConst())     objType = objType->stripConst();
if (objType && objType->isClass()) memberCallClass = objType->name;
```

**为什么不是新开一个 `normalizeObjectType()`**：`inferMember` 里已经有一份同款
三步（B34 的 const 类对象那批留下的）。这一批把差别收窄成"调用入口也得这么归一"，
而不是再造一个抽象 —— 两份实现收口是下一批的事（记在 §7）。
★ 顺序不能换：`T* const` 是 const 指针，先剥 const 会留下指针再剥指针一样能过，
但 `const T&` 先剥 const 就得到 `T&` 再剥引用 —— 两条都能过，本仓按"由外向内"
写，与 `Type::toString` 的读法一致。

### 2.2 实参个数：由调用点记录，不由被调方猜

`MemberExpr` 新增 `int callArity = -1`：`inferCall` 在推导 callee 之前把它置成
`expr.arguments.size()`，`inferMember` 读它，`-1` 表示"只是一次成员访问"。

**为什么不让 `inferMember` 自己数**：`inferMember` 拿到的是一个 `MemberExpr`，
它不知道外层是不是一次调用、调用带几个实参；让它去父节点找，等于把调用信息
反着往上游传。字段方向是对的：调用点的实参个数在**调用点**是已知的。

**为什么成员访问必须保持 -1**：`d.g` 没有实参可数，按 0 筛会把"名字存在但形参非空"
的方法全判死。`s.begin`（字段名撞方法名）这一族也会遭殃 —— 单测
`MemberCallArgs.FieldAccessKeepsArity` 钉住这条。

`findMethodInHierarchy` / `findMethodInClass` 新增 `arity` 形参，判据只有一行：

```cpp
if (arity >= 0 && method->parameters.size() != static_cast<size_t>(arity)) continue;
```

### 2.3 为什么两条必须同批

不修 2.1 就走不到 2.2 —— `declval<T>()` 的 `T&&` 认不出是类，调用根本进不了
类作用域判决，`callArity` 传下去也没人读。反过来，只修 2.1 会让 `OnlyInt` 那类
假阳性**从"偶然对"变成"稳定错"**：进主路之后主路确实按 `argTypes` 筛掉了，
但当主路落空、退回 `inferMember` 时，`inferMember` 仍按裸名首命中
⇒ 探测又把 `begin(int)` 当成了"有 begin"。

## §3 真实版多做了什么、为什么

| 本实现 | clang 的做法 | 简化/差异 |
|---|---|---|
| 显式剥 ptr/ref/const | 表达式类型从不带引用（[expr.type]/1），const 在 `QualType` 里随 `getAs<>` 一起处理 | 本仓 `Type` 是语法骨架、保留引用，这一步无法省 |
| `MemberExpr::callArity` 记录实参个数 | 调用表达式与成员表达式是两个 AST 节点，候选集在 `ActOnCallExpr` 时才知道实参 | 本仓 `MemberExpr` 兼任两者，加一位字段代替节点分离 |
| `findMethodInClass` 内联个数判据 | `AddMethodCandidate` 建候选时置 `Viable=false` + `ovl_fail_too_few_arguments` | 本仓不建候选集，直接在遍历里筛；诊断沿用既有"too few/many arguments" |
| 兜底路径仍按裸名首命中（只在个数不符时报错） | 没有"兜底路径"这回事，候选集只有一份 | 本仓主路与兜底是两段代码，这是 B73/B85 反复踩到的结构性代价 |

## §4 clang 源码对照表

| clang 文件:行:函数 | 本实现位置 | 简化了什么 |
|---|---|---|
| `clang/lib/Sema/SemaExprMember.cpp:681 LookupMemberExpr` | `semantic_analyzer.cpp:inferCall` 的 `memberCallClass` 推导 | clang 在 `LookupMemberExpr` 里按 `E1` 的**表达式类型**分派；本仓先归一类型树 |
| `clang/lib/Sema/SemaOverload.cpp:8017 AddMethodCandidate`（`MinRequiredArgs` / `Viable=false`） | `findMethodInClass` 的 `arity` 判据 | clang 建完整候选集再做转换序列排序；本仓先筛个数，再按 `argTypes` 择优 |
| `clang/lib/Sema/SemaOverload.cpp:13157`（`NumArgs < getMinRequiredArguments()` 的诊断） | 主路 BFS 的 `too few/many arguments` 文案 | 本仓用同名候选集的最窄/最宽形参给出文案 |
| `clang/lib/Sema/SemaExprMember.cpp:657 LookupMemberExprInRecord` | `findMethodInHierarchy` 的类 + 基类链 BFS | clang 走 `DeclContext` 查找，名字隐藏（[class.member.lookup]/3）天然成立；本仓是"本地找不到才上溯"，见 §7 |

## §5 可复现实验命令

```bash
# 集成用例（rc 应为 95）
./build-linux/minicc tests/tmpl/test_tmpl_86_member_call_arity_probe.cpp -o /tmp/t86 && /tmp/t86; echo $?
clang++-18 -std=c++20 tests/tmpl/test_tmpl_86_member_call_arity_probe.cpp -o /tmp/t86c && /tmp/t86c; echo $?

# 单测
./build-linux/unit_tests --gtest_filter='MemberCallArgs.*'

# 突变验证（2/2 两侧必红）
python3 tools/verify-member-call-arity-mutations.py
```

观测点不止 rc —— 三个关键日志形状：

```
[call] Container.begin(0 args) → int    [class-scoped member call]   ← 主路（归一成功）
[call] begin() → int (callee type)                                  ← 兜底（归一失败时）
[sfinae] [Semantic Error] ...: No member 'begin' in class 'OnlyInt'  ← 个数不符 ⇒ 软失败
```

## §6 关键过程 ASCII 图

两道闸与它们的失败面：

```
declval<T>() ⇒ T&&
      │
      ├─① 归一：剥引用 ⇒ T（class）──────────────┐
      │                                          ▼
      │                              ② 候选按实参个数筛
      │                                 ├─ 命中 ⇒ [class-scoped member call]
      │                                 └─ 落空 ↓
      └─① 落空（认不出类）─────────────► 兜底：inferMember
                                            ├─ arity 命中 ⇒ [member] ... (method)
                                            └─ 落空 ⇒ No member ⇒ SFINAE 软失败
```

`OnlyInt` 的零实参探测，两个版本各自错在哪：

```
修前： T&& 认不出类 ⇒ 兜底 inferMember(按裸名) ⇒ 命中 begin(int) ⇒ int ⇒ 探测成功 ✗
只修①： 主路命中不了（argTypes 筛掉）⇒ 兜底 inferMember(按裸名) ⇒ 仍假阳性 ✗
修后：  主路筛掉 ⇒ 兜底 inferMember(arity=0) ⇒ 筛掉 ⇒ No member ⇒ 软失败 ✓
```

## §7 边界与观测点

- **没做**：名字隐藏（[class.member.lookup]/3）—— D 声明 `f()`、基类 A 声明 `f(int)`
  时，clang 认为 `D::f` 隐藏 `A::f`、`d.f(7)` 直接报"太多实参"；本仓仍会上溯到 A
  找到 `f(int)`，只是主路最后仍按 D 的签名报错（`lang__test_basics_07` 的
  `[member] ... (method via 'A')` 这行就是它）。真要修需要"找到即可停"的声明集查找。
- **两份归一实现**：`inferCall` 与 `inferMember` 各有一份剥 ptr/ref/const，
  下一步应合成一个 `normalizeObjectType()`。
- **默认实参**：`findMethodInClass` 的个数判据是精确相等，`void f(int x = 0)`
  的零实参调用会被判死（clang 按 `MinRequiredArgs` 判）。
- **突变观测量的是日志不是 rc**：这两条判据在简单形态上"错也能答对"，
  老路径的兜底对 `Container` / `HalfRange` 都给出正确答案，所以 rc 抓不到。
  观测点：`[class-scoped member call]` 是否出现（判据①）、
  `(method, virtual)` 是否出现（判据②）。两条分别在单测侧各抓一例。
- **零漂移的账**：13 份基线漂移全部可解释 ——
  **6 份**「引用/const 对象三行合一行」（`basics_21` / `basics_40` /
  `tmpl_35/36/37/39`）、**1 份** `mi_13` 的 `(method, virtual)` → `(method)`（修正）、
  **1 份** `basics_07` 的 `via 'A'`（§7 第一条的既有边界外显）、
  **5 份** 是上一批没刷新基线留下的陈旧产物（`fold_01` 的 `true && true` 折叠 +
  `tmpl_80/81/82/83` —— 其中 tmpl_80/82 的 rc 从 1 变 0 属于上一批的修复，与本批无关）。
  本批**自己**造成的漂移只有前 8 份，且 rc 与运行输出零变化。

## 演进记录

| 日期 | 变更 |
|---|---|
| 2026-12-14 | 首批落地：对象归一三步 + `callArity` + `findMethodInHierarchy` 的 arity 判据；单测 4 例、集成 tmpl_86（rc=95）、突变 2/2；基线刷新至 209 份 |
