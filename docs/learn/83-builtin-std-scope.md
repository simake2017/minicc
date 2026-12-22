# 83. 内置 std shim 的名字归属：std 是名字表里的一层，不是当前命名空间

> 定位：用户指着 `semantic_analyzer.cpp:862` 问「这里是内置类么？」，随后点破
> 「std 里面的应该是 std ns 里面的，不应该是 currentNs」—— 顺着查实
> `std::false_type` / `std::true_type` 只登记在符号表、不在解析期名字表里，
> 类型名解析的 ④ 兜底按 `m_currentNamespace` 逐级拼候选名，`namespace N` 里写
> `std::false_type` 能过纯属外溯到全局恰好拼出原样。
> 这一批把内置 shim 的名字预置进名字表的 `std` 命名空间层（与 `std::declval`
> 同一处），让「名字归属」由名字表回答。
> 读者：`lookupVisibleType` 四段查找、`ParseScopeTable` 的维护者。
> 审法：先看 ④ 兜底的拼名口径错在哪，再看为什么预置进 `std` 层而不是改 ④，
> 最后看为什么集成 rc 与日志都不变、观测点在哪。
> 语义 oracle 为本机 clang++-18 -std=c++20。

## §0 定位与能力清单

| 写法 | 修前路径 | 修后路径 |
|---|---|---|
| `namespace N { std::false_type x; }` | ① canonical 落空 ⇒ ④ 拼 `N::std::false_type` 落空、外溯到全局拼出**原样**命中 | **① canonical 从 `N` 层链外溯找到 `std` 限定者 ⇒ ③ 命中登记类型** |
| `namespace std { false_type x; }` | ④ 把 `std` 当作用户声明的当前命名空间拼出 `std::false_type` | **① canonical 在 `std::` 层直接查到 `false_type`（日志形状不变）** |
| `namespace N { false_type x; }` | ④ 拼 `N::false_type` / `false_type` 全落空 ⇒ 拒收 | **不变，仍拒收 `unknown type name 'false_type'`** |
| `std::declval` | 构造函数已预置（Template 位） | **不变** |
| `std::void_t` | 不在符号表/类表，`resolveType` 按名识别 | **不变（本次不碰）** |

关键事实：**rc 与日志形状在三种形态上与修前逐字节一致**。变化的是判决走哪条路
（④ 兜底 → ①③ 正常解析）以及名字表里 `std::false_type` 的分类答案 ——
这与 B88「观测点是日志形状不是 rc」是同一类情形：老路径的兜底碰巧也能答对。

## §1 理论背景

- **[basic.lookup.qual]/1**：限定名 `std::false_type` 的首段 `std` 由无限定查找
  （沿可见层链由内向外）找到，后续段只在前段落到的作用域里查、不外溢。
  `std` 是名字里的命名空间限定者，**与"当前分析到哪个命名空间"无关**。
- **名字解析的答案来自声明所在的作用域**：`std::false_type` 的归属是
  `std::` 这一层作用域（`ParseScopeTable` 里 `std` 的 `scopePath = "std::"`），
  不是运行期状态 `m_currentNamespace`（B90/B79 收口后的既有方向）。
- **本仓修前病灶**：`registerBuiltins()` 的 `injectTraitClass` 把
  `std::false_type` / `std::true_type` 直接 `globalScope()->define(...)` 写进
  符号表（键是扁平字符串 `std::false_type`）；AST 里没有对应声明节点，
  `seedNameScopes` 扫 AST 时看不到它们 ⇒ `ParseScopeTable` 里没有 `std` 层下
  这两个名字 ⇒ `canonical("std::false_type", start)` 返回空串 ⇒ 必落 ④ 兜底。
- **④ 兜底的口径错**：它用 `m_currentNamespace` 逐级外溯拼 `scope + "::" + name`。
  对 `N` 里的 `std::false_type`，候选是 `N::std::false_type`、`std::false_type`
  —— 命中只是外溯到全局后恰好拼出原样；对 `std` 里的 `false_type`，候选
  `std::false_type` 把 `std` 当成了当前命名空间层。名字的归属没有被"查"，只是"拼"。

## §2 设计决策

### 2.1 预置进名字表的 std 命名空间层

`SemanticAnalyzer` 构造函数里已有一段「为无需源码声明的内建名字预置解析期
名字种类」的代码（`std::declval` 用），原地扩两行：

```cpp
m_parseScopes.openScope(ScopeKind::Namespace, "std", ScopeBit::Namespace);
m_parseScopes.declare("declval", ScopeBit::Template);
m_parseScopes.declare("false_type", ScopeBit::Type);
m_parseScopes.declare("true_type", ScopeBit::Type);
m_parseScopes.leave();
```

- `openScope(Namespace, "std", ...)` 在全局层登记作用域名字 `std`（`scopePath = "std::"`），
  `leave()` 把 `std::` 层的名字并入持久上下文 `m_contexts["std::"]` ——
  与源码里 `namespace std { ... }` 经 `enter/leave` 产出的结构完全相同。
- 之后任何位置的 `std::false_type`：`canonical` 首段 `std` 由起点层链找到全局层的
  `std`（内层遮蔽外层），末段 `false_type` 只在 `std::` 层查（不外溢）⇒ 返回
  登记名 `std::false_type`；`lookupVisibleType` ③ 的 `registeredType` 命中
  `m_classTypes["std::false_type"]`（`injectTraitClass` 早已在写）。
- level 判定不变：`m_currentNamespace` 逐级外溯匹配到 `registered` 时，
  `std` 内写短名 ⇒ level 2 打既有 `[resolve] 'false_type' 在命名空间 'std' 内 ⇒ std::false_type`；
  其他位置 ⇒ level 3 不打日志 —— 既有日志契约逐字节保留。
- 时序安全：构造函数先于解析；`seedNameScopes` 若遇到源码里的 `namespace std`，
  `enter()` 会把 `m_contexts["std::"]` 的既有名字带进来合并（位并集），
  `declval` 与两个 trait 名不丢。

### 2.2 为什么不动 ④ 兜底

备选方案是在 ④ 里按 `name` 自带的 `::` 切前缀查符号表。否决理由：那等于在
`ParseScopeTable` 之外再造一份限定名解析（旁路事实），答不出遮蔽与相对名；
B79/B90 的方向是「名字解析的答案由名字表给」。本次只把内置 shim 送进表里，
④ 保留为「既不在 AST 种子、也没进名字表」的遗留兜底，注释更新说明它不再是
shim 的通道。

### 2.3 为什么 rc 与日志零漂移

修前 ④ 与修后 ①③ 对三种形态给出相同的 `hit.type / hit.level / hit.scope`：

- `namespace N { std::false_type x; }`：两边都是 level 3、scope 空、无日志；
- `namespace std { false_type x; }`：两边都是 level 2、scope `"std"`、同一行日志；
- `namespace N { false_type x; }`：两边都落空拒收。

因此集成与日志基线零漂移；可观测差异落在**名字表分类 API**
（`classifyParseQualified("std::false_type")` 由 0 变为 `ScopeBit::Type`；
`std` 内 `classifyParseName("false_type")` 由 0 变为 `Type`）——单测钉住这里。

## §3 真实版多做了什么、为什么

| 本实现 | clang 的做法 | 简化/差异 |
|---|---|---|
| 构造函数在 `ParseScopeTable` 预置 `std` 层（Namespace + Type 位） | clang 的 `std::false_type` 来自真实头文件解析出的 `NamespaceDecl` / `ClassTemplateSpecializationDecl`，名字挂在 `DeclContext` 上 | 本仓没有完整 `<type_traits>`，用内建垫片模拟；显式登记进同一张名字表，走同一条 `canonical` |
| `canonical` 按层链换算登记名，③ 查 `m_classTypes` / 符号表 | `LookupQualifiedName` 逐段落 `DeclContext*`，直接拿到声明 | clang 没有"扁平键名字表"；本仓的名字是字符串键，归属靠 `NameInfo::scopePath` |
| ④ 按 `m_currentNamespace` 拼候选（遗留兜底） | clang 无此步（没有"运行期当前命名空间"参与名字解析） | 本仓过渡期兜底；已不再承载内置 shim |
| 预置与源码 `namespace std` 通过 `enter()` 的 `m_contexts` 合并 | clang 重开命名空间即在同一 `NamespaceDecl` 上追加成员 | 同一语义的简化实现 |

## §4 clang 源码对照表

| clang 文件:行:函数 | 本实现位置 | 简化了什么 |
|---|---|---|
| `clang/lib/Sema/SemaLookup.cpp:LookupQualifiedName`（限定名逐段落 `DeclContext`） | `src/sema/parse_scope.cpp:ParseScopeTable::canonical` | clang 落到声明指针；本仓用路径字符串层链 + `lookupInPath` |
| `clang/lib/Sema/SemaLookup.cpp:LookupUnqualified`（首段由内向外、内层遮蔽） | `canonical` 的起点层链 + `lookupInPath` | 同上；层链由 `startPath` 逐级去尾生成 |
| `clang/lib/Sema/SemaDecl.cpp:PushOnScopeChains`（名字登记进当前 `DeclContext`） | `semantic_analyzer.cpp` 构造函数里的 `openScope / declare / leave` | clang 建 `NamedDecl` 节点挂链；本仓只在 `ParseScopeTable` 记位与路径 |
| `clang/lib/AST/DeclBase.cpp:DeclContext` 链（命名空间成员归属） | `injectTraitClass` 的 `std::false_type` 键 + 名字表 `std::` 层 | clang 一个 `std` 命名空间实体同时容纳符号与类型；本仓符号表扁平键 + 名字表分层并存 |

## §5 可复现实验命令

```bash
# 三个探针（行为与修前逐字节一致；修后 ①③ 命中、④ 不再触达）
./build-linux/minicc tests/lang/test_basics_69_builtin_std_scope.cpp -o /tmp/t69 && /tmp/t69; echo $?   # 31
clang++-18 -std=c++20 tests/lang/test_basics_69_builtin_std_scope.cpp -o /tmp/t69c && /tmp/t69c; echo $?  # 31

# 负例（rc 应为 1，诊断 unknown type name 'false_type'）
./build-linux/minicc tests/lang/test_basics_70_builtin_short_name_error.cpp -o /tmp/t70

# 单测（5 例：std 层限定名分类 / 短名仅 std 内可见 / N 内限定名 / std 内短名 / 非 std 短名拒收）
./build-linux/unit_tests --gtest_filter='BuiltinStdScope.*'

# 突变验证（2/2 单测侧必红）
python3 tools/verify-builtin-std-scope-mutations.py
```

关键日志形状（`namespace std { false_type sf; }`）：

```
  [resolve] 'false_type' 在命名空间 'std' 内 ⇒ std::false_type
  [register] global variable 'std::sf' : std::false_type
```

`namespace N { std::false_type f; }` 时无 `[resolve]` 行，注册行：

```
  [register] global variable 'N::f' : std::false_type
```

## §6 关键过程 ASCII 图

修前（④ 兜底按当前命名空间拼名）：

```
namespace N { std::false_type f; }
        │ lookupVisibleType("std::false_type")
        ▼
① canonical("std::false_type", "N") ── 名字表里 std 层没有 false_type ──▶ "" 落空
② 类作用域链 ── 未中
③ registered = "" ── 未中
④ scope = "N" ─▶ 候选 "N::std::false_type" 落空
   scope = ""  ─▶ 候选 "std::false_type"   命中（拼出了原样！）
```

修后（名字表回答归属）：

```
构造函数预置：
  openScope(Namespace, "std")        全局层登记 std → scopePath "std::"
  declare("false_type", Type)        std:: 层里有 false_type
  leave()                            持久上下文 m_contexts["std::"]
        │
        ▼
namespace N { std::false_type f; }
        │ canonical("std::false_type", "N")
        ▼
首段 std：查 "N::" 落空 → 查 "" 命中（scopePath "std::"）
末段 false_type：只在 "std::" 层查 → 命中
        │
        ▼
registered = "std::false_type" ──▶ ③ registeredType 命中 m_classTypes
```

## §7 边界与观测点

- **Out of Scope**：`std::void_t` / `std::integral_constant` / 完整 std 头文件体系；
  ④ 兜底的删除与其余下消费者清点；用户重开命名空间 `std` 的合法性检查
  （UB 形态，行为与改前一致）；`std::false_type::value` 在普通表达式中仍不可用
  （静态常量折叠的既有边界，与本条无关）。
- **突变观测点**（`tools/verify-builtin-std-scope-mutations.py`，2/2 单测侧红）：
  - `seed-dropped`：去掉两行 `declare` ⇒ `classifyParseQualified("std::false_type")`
    掉回 0，`BuiltinStdScope` 4 例红；
  - `seeded-at-global-not-std`：把两个名字登记到全局层而非 `std` 层 ⇒
    限定名查不到、全局短名泄漏，`BuiltinStdScope` 4 例红（std 层不外溢被破坏）。
  - 集成侧在两种突变下 rc 与日志都不变 —— 这正是「观测点是名字表分类，不是 rc」
    的旁证（与 B88 同款说明）。
- **基线账**：既有 217 份集成基线**逐字节零漂移**；新增 `test_basics_69`（rc=31，
  双对拍 clang）与负例 `test_basics_70`（rc=1），保存后 **219** 份；单测新增
  `BuiltinStdScope.*` 5 例；全量 ctest **602/602** 全绿。

## 演进记录

| 日期 | 变更 |
|---|---|
| 2026-12-21 | 首批落地：构造函数在名字表预置 `std` 命名空间层的 `false_type` / `true_type`（与 `declval` 同一处）；④ 兜底注释更新（不再承载 shim）；单测 `BuiltinStdScope.*` 5 例、集成正例 basics_69（rc=31）与负例 basics_70（rc=1）、突变 2/2；基线 217 → 219 份 |
