# 69. 限定名的命名空间链外溯

> 定位：`canonicalQualifiedName` 是表达式域与继承域**共用**的那一个换算点。
> 本篇讲它比 learn/68 多出来的那一步：**逐级外溯命名空间链**。
> 病灶有两张脸 —— ① 继承域：`a::b` 内写 `b::C`（`b` 是 `a` 的成员，外层可见）
> 被拼成 `a::b::b::C` 而拒收；② 表达式域：`outer` 内写 `inner::Q::sv`，静态成员的
> 扁平键是 `outer::inner::Q::sv` ⇒ `Undefined variable`。
> 标准：[basic.lookup.unqual]/7（由内向外）、[basic.lookup.qual]/1（首段可以是命名空间）。
> 关联：[基类名的两种口径](68-base-class-name-canon.md)（本篇是它的第②步扶正）、
> [限定名的两种口径](67-qualified-name-canon.md)、[作用域即身份](49-scope-qualified-names.md)。

## §0 定位与能力清单

| 形态（当前命名空间 → 源码写法） | 修前 | 修后 |
|---|---|---|
| `a::b` → `struct D : b::C` | rc=1 `Base class 'b::C' not found` | rc=8（clang 同值） |
| `outer` → `inner::Q::sv`（静态成员） | rc=1 `Undefined variable 'inner::Q::sv'` | rc=25（clang 同值） |
| `outer` → `inner::Q q;`（类型名声明） | 通过（类型名走另一条链） | **不变** |
| 全局 → `ns::B`（写全） | 通过 | **不变**（换算日志都不出现） |
| `ns` → `B`（裸名） | 通过 | **不变** |
| 任意 → `NoSuch::Q::sv` | `Undefined variable 'NoSuch::Q::sv'` | **不变**（仍拒收，文案仍是原拼写） |
| `a::b` → `struct D : b::NoSuch` | `Base class 'b::NoSuch' not found` | **不变** |

## 1 理论背景

**① 命名空间名字在符号表里根本不存在 —— 但它在作用域里是可见的。**

| 事实 | 出处 |
|---|---|
| 命名空间成员在登记时加命名空间前缀 | `processNamespaceDecl:1644`（`m_currentNamespace + "::" + name`） |
| 符号表只有 7 类 `SymbolKind`，**没有 Namespace** | `semantic_analyzer.h:24` |
| 命名空间的"当前层"只是一个字符串前缀 | `m_currentNamespace` |
| 命名空间名不注入外层作用域，但在**嵌套层内**可见 | [namespace.udir]、[basic.scope.namespace] |

所以 `lookupVisibleType("inner")` 返回 `level=0` **不代表 inner 不可见** —— 它只代表
"这张表不回答命名空间的问题"。换算必须自己按字符串前缀把命名空间那段补出来。

**② 补全的顺序就是 [basic.lookup.unqual]/7 的顺序。**

```text
   namespace a { namespace b {
       struct C {};                 // 登记名 a::b::C
       struct D : b::C {};          // 源码写法 b::C
   } }

   候选顺序（由内向外）：
     ① a::b  + "::" + "b::C"   ⇒  a::b::b::C    ✗ 不存在
     ② a     + "::" + "b::C"   ⇒  a::b::C       ✔ 命中
     ③ ""    + "::" + "b::C"   ⇒  b::C          ✗ 全局没有 b
   ⇒ 三档都试，缺任何一档就有合法写法被拒。
```

★ 只试"① 当前命名空间整串"就是 learn/68 的第②步 —— 它对 `outer` 内的 `inner::B`
成立（当前那档恰好对），对 `a::b` 内的 `b::C` 不成立。**用户的追问正是从这一档问出来的。**

**③ 表达式域为什么是另一张脸。** 继承域的键是 `m_classDecls`（类名 → 声明），
表达式域的键是**符号表的扁平键** `登记类名::成员名`：

| 域 | 源码写法 | 键 | 换算点 |
|---|---|---|---|
| 继承 | `b::C` | `m_classDecls["a::b::C"]` | `canonicalBaseName`（写回 AST） |
| 字段/静态成员 | `inner::Q::sv` | `m_symbolTable["outer::inner::Q::sv"]` | `canonicalQualifiedName`（查不到时补一次） |
| 类方法调用 | `inner::Q::f()` | 类方法表 `裸成员名` + 起点类 | `inferCall` 的限定分解 |

## 2 病灶

```text
   inferVar(expr.name = "inner::Q::sv")
        │
        ├─[1] 类内限定分支：qualifier = "inner::Q"
        │      registeredClassName("inner::Q") ⇒ 原样（首段是命名空间，答不了）
        │      isClassOrBaseOf("outer::D", "inner::Q") ⇒ false   ← 静默跳过
        │
        ├─[2] m_symbolTable.lookup("inner::Q::sv")
        │      键其实是 "outer::inner::Q::sv"                     ← 不命中
        │
        └─[3] 逐层兜底全落空 ⇒ Undefined variable 'inner::Q::sv'
```

## 3 设计决策

### 3.1 一个换算点，两个域共用

```cpp
std::string SemanticAnalyzer::canonicalQualifiedName(const std::string& spelled) {
    // 第一步：类作用域可见名（裸名 / 类内嵌套类 / 命名空间链逐级外溯都由它答）
    const std::string viaClass = registeredClassName(spelled);
    if (m_classDecls.count(viaClass)) return viaClass;
    // 第二步：命名空间链逐级外溯（首段是命名空间时第一步必然落空）
    std::string scope = m_currentNamespace;
    while (true) {
        const std::string candidate = scope.empty() ? spelled : scope + "::" + spelled;
        if (m_classDecls.count(candidate)) return candidate;
        if (scope.empty()) break;
        const size_t sep = scope.rfind("::");
        scope = (sep == std::string::npos) ? std::string() : scope.substr(0, sep);
    }
    // 第三步：都不中 ⇒ 原样（诊断说用户写的名字；非法程序仍拒收）
    return spelled;
}
```

`canonicalBaseName` 退化成一行转发 —— **判据只有一份**，按域命名的入口只为调用点可读。

| 判据 | 摘掉会怎样 | 突变 |
|---|---|---|
| 第一步 | 裸名 / 类内相对全灭 | m1 |
| 第二步·当前档 | `inner::B`（learn/68 ④）灭 | m4 |
| 第二步·外溯 | `b::C` 灭（本批新增能力） | m2 |
| 第三步·存在性守卫 | 诊断出现用户没写过的名字 | m3 |

### 3.2 表达式域：只加一次"查不到再按登记键查一次"

`inferVar` 的符号表那一步改成两段（**先按原拼写查** ⇒ 全限定写法零漂移；
查不到再换算），命中后把 `expr.name` 回填成登记键，CodeGen 才能按它取全局符号：

```cpp
Symbol* sym = m_symbolTable.lookup(expr.name);
if (!sym) {
    if (auto sep = expr.name.rfind("::"); sep != std::string::npos) {
        const std::string qualifier = expr.name.substr(0, sep);
        const std::string member    = expr.name.substr(sep + 2);
        const std::string canon     = canonicalQualifiedName(qualifier);
        if (canon != qualifier && m_symbolTable.lookup(canon + "::" + member)) {
            // 日志：[resolve] 限定名 'inner::Q::sv' ⇒ 登记名 'outer::inner::Q::sv'
            expr.name = canon + "::" + member;
            sym = m_symbolTable.lookup(expr.name);
        }
    }
}
```

★ 顺序很关键：**先原拼写、后换算**。反过来会让所有全限定写法都走一次换算
（日志多一行、基线全漂），而且"换算改错名字"的风险会被放大到每条路径。

### 3.3 换算失败时不动诊断

第三步返回**原拼写**，于是 `NoSuch::Q::sv` 的诊断仍说 `NoSuch::Q::sv`（正例 56 钉住），
`b::NoSuch` 的基类诊断仍说 `b::NoSuch`。这是 B75 的 m3 教训的直接延续：**补全 ≠ 造名**。

## 4 clang 源码对照

| clang 位置 | 干什么 | 本实现位置 | 简化了什么 |
|---|---|---|---|
| `Sema::LookupUnqualified` / `LookupQualifiedName`（SemaLookup.cpp） | 走 Scope 链，每层含命名空间与 using 指令 | `canonicalQualifiedName` 第二步的 while | 只有 `m_currentNamespace` 字符串，没有 using、没有 inline namespace |
| `Sema::ActOnIdExpression` → `CXXScopeSpec`（SemaExprCXX.cpp） | 限定名先解析成 `DeclContext`，再在其中查找 | `rfind("::")` 切段 + 逐档前缀 | clang 绑定 DeclContext 指针；本实现拼字符串 |
| `LookupResult` 的 `NotFound` 处理 | 找不到时保留原拼写做诊断 | 第三步 `return spelled` | 一致 |

★ clang 没有"扁平键"这一层：静态成员的查找发生在 DeclContext 里，名字本就带上下文。
本实现的 `m_symbolTable["类::成员"]` 是字符串键，才必须把相对写法补成登记名。

## 5 可复现实验

```bash
cd /root/cppproject/mycompiler && ./build.sh

# ① 继承域：a::b 内写 b::C（修前：Base class 'b::C' not found）
cat > /tmp/n1.cpp <<'EOF'
namespace a { namespace b { struct C { int v; C() { v = 8; } };
    struct D : b::C { D() : C() {} int g() { return v; } }; } }
int main() { a::b::D d; return d.g(); }
EOF
./minicc /tmp/n1.cpp -o /tmp/n1 && /tmp/n1; echo "rc=$?"          # 8
clang++-18 -std=c++20 /tmp/n1.cpp -o /tmp/n1c && /tmp/n1c; echo "clang rc=$?"

# ② 表达式域：outer 内写 inner::Q::sv（修前：Undefined variable）
cat > /tmp/n2.cpp <<'EOF'
namespace outer { namespace inner { struct Q { static int sv; int v; Q() { v = 3; } }; }
    int inner::Q::sv = 11;
    struct D { int g() { return inner::Q::sv; } }; }
int main() { outer::D d; return d.g(); }
EOF
./minicc /tmp/n2.cpp -o /tmp/n2 && /tmp/n2; echo "rc=$?"          # 11

# ③ 反方向：补不出就拒收、且诊断保留原拼写
printf 'namespace o { struct D { int g(){ return NoSuch::Q::sv; } }; }\nint main(){ o::D d; return d.g(); }\n' > /tmp/n3.cpp
./minicc /tmp/n3.cpp -o /tmp/n3      # Undefined variable 'NoSuch::Q::sv'

# ④ 单测 + 突变验证
./build-linux/unit_tests --gtest_filter='QualifiedNameNsChain.*'   # 6 例
./tools/verify-base-class-canon-mutations.sh                       # 4 条判据
```

## 6 边界（如实登记）

1. **using 指令 / inline namespace 不参与外溯**：`namespace a { using namespace a::b; }`
   这类不改变候选前缀，故 `C c;` 仍找不到。
2. **别名命名空间（`namespace ab = a::b;`）未支持**。
3. **初始化列表不认限定构造名**（`D() : ns::B() {}` / `D() : Outer::Inner() {}`）
   —— parser 的 mem-initializer 只接受裸名，**另立 B77**，与本篇判据无关。
4. **`::ns::B`（前导全局限定）仍不支持**。
5. 表达式域只补了 `inferVar` 的符号表路径与三个限定者使用点；
   `obj.Q::m` 形式若 `Q` 是命名空间（`obj.ns::m`）仍走原路（非法程序，clang 也拒）。
6. 类模板名不做这个换算（模板蓝图表 `m_classTemplates` 的键口径未纳入）。

## 7 测试与突变验证

- 单测 `tests/unit/test_qualified_name_ns_chain.cpp`（`QualifiedNameNsChain.*` **6 例**）：
  ① `a::b` 内 `b::C` ② 相对路径取静态成员（断言日志里的换算行）
  ③ 写全的写法**不出现**换算日志（零漂移）④ 相对类型名声明
  ⑤ 补不出时诊断保留原拼写 ⑥ 相对基类名缺失时的诊断
- 集成正例 `test_basics_55_ns_chain_qualified.cpp`（rc=**25**，两个域合一个程序，
  与 clang 对拍；★ 其中 `inner::Q::sv` 真的走了扁平键换算）；
  负例 `test_basics_56_ns_chain_missing_error.cpp`（rc=1，诊断含 `NoSuch::Q::sv`）。
- 突变验证 `tools/verify-base-class-canon-mutations.sh`：**4 条**，两侧全红：

| 突变 | 单测侧 | 集成侧 |
|---|---|---|
| m1 换算退化为恒等 | 基类域 ①②③④ + 表达式域 ①② | 52 编译失败、55 编译失败 |
| m2 只拼当前整串（不外溯） | 表达式域 ① | 55 编译失败（D 的基类 `b::C`） |
| m3 去掉存在性守卫 | 基类域 ⑦ + 表达式域 ①⑥ | 54/56 诊断名变化 |
| m4 命名空间链整段退场 | 基类域 ④ + 表达式域 ①② | 52/55 编译失败 |

★ 两条经验：
1. **m2 与 m4 是不同粒度**：m4 摘掉整档（`inner::B` 也灭），m2 只摘"外溯"（
   只有"再外一层才拼得对"的 `b::C` 灭）。两者都红，说明「当前档」和「外溯」**各自承重**。
2. **换算日志本身也是契约**：③ 号单测断言"写全的写法不产生换算日志"，
   防止有人为了省事把换算挪到 lookup 之前（那会让全部既有基线的 `[resolve]` 行漂移）。

## 8 真实版多做了什么、为什么

- **DeclContext 链**：clang 的限定名解析结果是一串 `DeclContext*`，命名空间、类、函数
  都是同一种节点；本实现只有"字符串前缀 + 两处键表"，故必须显式按 `::` 切段并逐档拼接。
- **using 指令参与查找**：`LookupDirect` / `LookupQualifiedName` 会把 using 引入的名字
  摊平；本实现完全没有 using（learn/66 已登记为边界）。
- **重名解析后的诊断**：clang 的 `LookupResult` 区分 NotFound / Ambiguous / Found，
  并带"最近似候选"建议；本实现只有 找到了 / 没找到 二值。

## 9 演进记录

- 2026-11-29：本篇落地（BUGS.md **B76**）。
  起点是用户对着 `semantic_analyzer.cpp:786` 问的那句「**这个地方是 ns 不可见么**」——
  我核对后确认：`lookupVisibleType` 只答类型名，命名空间在符号表里根本没有条目，
  `:786` 的「命名空间 / 不可见」把两种完全不同的情况写在了一起（注释已按用户要求
  补了六个例子重写）。紧接着用户追问「**比如 ns { class B{}, class D:: ns::B{}}
  这样不行？**」—— 实测发现这种写法**本来就能过**（源码写法恰好等于登记名），
  真正失败的是"再外一层"那档（`a::b` 内的 `b::C`）与表达式域（`inner::Q::sv`）。
  ✓ 用户的两次追问把「我以为的不可见」纠正成「表答不了」，也把范围从"改名注释"
  扩成"一档新的外溯 + 表达式域接入"。
- 同时撞出并另立 **B77**（初始化列表不认限定构造名，parser 域）。
- 2026-11-29（**后续演进**）：本篇的第二步（`m_currentNamespace` 逐级外溯）已被
  [learn/71](71-qualified-name-scope-table.md) **整体收编** —— 判据搬进
  `ParseScopeTable::canonical`，`registeredClassName` 删除，本篇 §3.1 的代码只作历史记录读。
  本篇的语义结论（逐级外溯、补不出就保留原拼写）**全部保留**，只是答案的来源从
  "Sema 自己拼串"改成"查名字表"（BUGS.md B79）。★ 改造过程中还发现本篇的一处隐性
  依赖：那些"能过"的用例其实是靠 driver 一路只用一个 Sema；换成单测的
  `Parser + 另起 Sema` 构造就会全灭 ⇒ learn/71 补了 `seedNameScopes`。
