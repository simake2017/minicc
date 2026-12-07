# 71. 限定名的答案来自名字表

> 定位：**相对写法 → 登记名** 的答案只有一个来源 —— `ParseScopeTable::canonical`。
> 前两批（learn/68 的 `registeredClassName`、learn/69 的命名空间链外溯）都是在
> Sema 里**用字符串前缀猜**作用域，而解析期名字表里**本来就有**这件事
> （`NameInfo::scopePath`：名字 → 它引入的作用域）。本篇把判据搬进表里，
> 并让分析期从 AST 重灌一遍作用域名字 —— 答案只取决于 AST，不取决于"谁解析的"。
> 源码锚点：[basic.lookup.unqual]/7（首段由内向外）、[basic.lookup.qual]/1（逐段不外溢）；
> `clang/lib/Sema/SemaLookup.cpp:LookupUnqualified` / `LookupQualifiedName`。
> 关联：[基类名的第三种口径](68-base-class-name-canon.md)、
> [限定名的命名空间链](69-qualified-name-namespace-chain.md)、
> [作用域即身份](49-scope-qualified-names.md)。

## §0 定位与能力清单

| 形态（起点 → 源码写法） | 修前 | 修后 |
|---|---|---|
| 命名空间限定的**自由函数**：`outer` → `inner::helper()` | 能过，但靠 `inferCall` 的另一条兜底扫描 | 过，且走同一条判据（日志 `[call] 限定名 … ⇒ 登记名 …`） |
| 命名空间限定的**全局变量**：`outer` → `inner::gv` | 同上（`inferVar` 兜底） | 同上（日志 `[resolve] …`） |
| 类内方法里的相对限定：`outer::D::g` → `inner::helper()` | 起点必须是命名空间才猜得中 | 起点是类也行（逐级外溯到 `outer::`） |
| 带段相对名：`a::b` 内写 `b::C` | learn/69 已修（自己拼串） | **不变**（改由表回答） |
| 写全的写法：全局写 `ns::B` | 原样 | **不变**（零漂移） |
| 补不出来：`inner::NoSuch` | 诊断保留源码拼写 | **不变**（存在性守卫，负例 59 钉住） |
| 表里没有解析期事实（单测另起 Sema） | **9 个既有单测红** | 绿（`seedNameScopes` 从 AST 重灌） |

## 1 理论背景

**① 四种"名字口径"必须先分清，否则永远在补丁上打补丁。**

| 口径 | 例 | 谁在用 |
|---|---|---|
| 源码拼写 / 可见名 | `C`、`B::C`、`inner::helper` | 用户写的代码、诊断文案 |
| 源码写法 / 声明写法 | `struct D : b::C` 的 `b::C` | `ClassDecl::baseClassNames` |
| 登记名（全限定） | `Outer::Inner`、`outer::inner::helper` | `m_classDecls` / `m_classTypes` / 符号表的扁平键 |
| 裸名 | `D` | 方法表（`类::方法名` 之外的另一半）、`Scope::names` 的键 |

**② 名字表里已经有"名字 → 作用域"这座桥。**

```text
   Scope { path = "outer::"          names: { inner → {bits=Namespace, scopePath="outer::inner::"} } }
   Scope { path = "outer::inner::"   names: { Q     → {bits=Type,      scopePath="outer::inner::Q::"} } }

   "inner::Q::sv"（起点 outer::inner::）
     ├─ 首段 inner：在 "outer::inner::" ✗ → 逐级外溯 → "outer::" ✓ ⇒ scopePath = "outer::inner::"
     ├─ 中段 Q    ：在 "outer::inner::" ✓ ⇒ scopePath = "outer::inner::Q::"
     └─ 末段 sv   ：在 "outer::inner::Q::" 必须【存在】⇒ 存在则答案 = path + "sv"
   ⇒ 整条链上没有任何一步是"猜"：每一步都是一次真实登记的名字查找。
```

**③ 答案必须由**分析期**的表给，而解析期的表只服务解析期的消歧。**

Parser 在 `classifyParseQualified` 一族里用这张表回答"这个裸名是类型还是变量"
（learn/47、learn/52）。那是一次**时序上**的辅助；而 `canonical` 是**语义**问题，
它的答案不该依赖"Parser 当时那张表还在不在内存里"。clang 的做法是
DeclContext 由 Sema 持久持有，Parser 的 Scope 节点只是临时——本仓的对应物是
表里的 `m_contexts`（持久上下文）：离开作用域后名字仍在，且可以**重复灌入**。

## 2 病灶

```text
   修前（同一个问题两条事实、三处实现）：
   ┌─ canonicalQualifiedName
   │    ① registeredClassName（类作用域可见名，learn/68）
   │    ② m_currentNamespace 逐级外溯（learn/69）
   │    ⇒ 全是【Sema 自己拼字符串猜】：拼得中就是运气好，拼不中就拒收
   ├─ inferCall：限定者不是类 ⇒ 拼 registered = cls + "::" + member
   └─ inferVar ：符号表先原拼写、查不到再按换算结果查一次
   ⇒ 命名空间限定的自由函数 / 全局变量没有判据钉住（只是"恰好能过"）
```

**体检结果**：把判据换成查表（删掉 `registeredClassName` 与拼串的两步）后，
**9 个既有单测立刻变红**（`b::C`、`inner::Q::sv`、嵌套类基类、命名空间裸名……）。
红的原因不是判据错，而是：**这些单测构造的是"另一个 Sema"** ——
`Parser parser(lexer.tokenizeAll());`（Parser 自持一个 Sema）之后另起
`SemanticAnalyzer sema; sema.analyze(unit);`。表里的作用域事实在 Parser 那个 Sema 里，
分析用的这个 Sema 一片空白。

★ 这就是"两份事实"的真实形态：driver 一路只用一个 Sema（`main.cpp:611` 起
`parser.setSema(&semaAnalyzer)`），所以**恰好**对；换任何一个消费者就露馅。

## 3 设计决策

### 3.1 判据搬进表：`ParseScopeTable::canonical(spelled, startPath)`

```cpp
// 拆段（按整对 "::"，前导 "::" = 只从全局找）
// 起点层链：startPath 自身 → 逐级去尾 → 全局 ""
// 首段：沿层链由内向外，首命中即停（内层遮蔽外层）
// 后续段：只在前一段落到的那层里查（不外溢），且必须引入作用域
// 末段：必须在最终那层里【存在】—— 否则返回空串
```

`canonical` 是 `classifyQualified` 的"给答案版"：两者共用 `lookupInPath`
（活作用域优先、持久上下文兜底），只是一个答"它是什么"，一个答"全名怎么写"。

### 3.2 适配器只负责两件事

```cpp
std::string SemanticAnalyzer::canonicalQualifiedName(const std::string& spelled) {
    const std::string start = m_currentClassName.empty() ? m_currentNamespace
                                                        : m_currentClassName;
    const std::string resolved = m_parseScopes.canonical(spelled, start);
    if (!resolved.empty()) return resolved;
    return spelled;   // 查不到 ⇒ 原样（诊断说用户写的名字，非法程序仍拒收）
}
```

起点层（当前类 / 当前命名空间）由 Sema 提供；**"怎么找、找到哪个全名"全在表里**。

### 3.3 答案来源要自我完备：`seedNameScopes`

```cpp
void SemanticAnalyzer::analyze(TranslationUnit& unit) {
    seedNameScopes(unit.declarations);   // AST → 表（命名空间 / 类 / 嵌套类）
    registerBuiltins();
    ...Pass 1...
}
```

- **为什么从 AST 灌**：`analyze()` 完全可能跑在"没参与这次解析"的 Sema 上（单测即如此）；
  从 AST 重灌让判据只依赖 AST。对应 clang 的 DeclContext 由 Sema 持久持有、
  不从 Scope 节点反推。
- **为什么在 Pass 1 之前**：那时 AST 里还是源码写法（裸名），
  `processNamespaceDecl` / `processClassDecl` 之后它们才被改成登记名。
- **为什么是位并集**：`openScope` 对同名条目做位并集，所以"解析期已登记过"与
  "这里再灌一遍"结果相同 ⇒ driver 路径零漂移。
- **灌什么、不灌什么**：只灌**引入作用域**的名字（命名空间 / 类 / 嵌套类）。
  别名、枚举项、成员名不是限定名的限定者，不进表（边界见 §6）。

### 3.4 切段必须按整对 `"::"`

修表的过程中撞出的一个真 bug：早期实现逐个 `':'` 切，`"b::C"` 被切成
`["b","","C"]` —— 中间空段被当作限定者去查，必然落空 ⇒ **所有带段相对名全灭**。
`classifyQualified` 里因为多一句 `if (seg.empty()) continue;` 侥幸躲过，
`canonical` 没有 ⇒ 才暴露出来。现在按整对切，两边都不依赖"空段跳过"。

| 判据 | 摘掉会怎样 | 突变 |
|---|---|---|
| 首段由内向外 | 类内相对基类 / 相对限定名全灭 | m2 |
| 后续段不外溢 | 会拼出"看起来对"的幻影名字 | m3 的邻域 |
| 末段存在性守卫 | 诊断出现用户没写过的名字 | m3 |
| 按整对 `"::"` 切段 | 带段相对名全灭（`b::C`） | m4 |

## 4 clang 源码对照

| clang 位置 | 干什么 | 本实现位置 | 简化了什么 |
|---|---|---|---|
| `Sema::LookupUnqualified` / `LookupQualifiedName`（SemaLookup.cpp） | 走 Scope 链与 DeclContext 链查找，含 using 指令 | `ParseScopeTable::canonical` | 只有 namespace/class 两类 + 字符串路径，无 using / inline namespace |
| `Parser::ParseCXXScopeSpecifier` → `CXXScopeSpec` | 把限定名解析成 `DeclContext*` 链 | 按 `::` 拆段 + 逐段 `lookupInPath` | clang 存指针，本仓拼字符串 |
| `Sema::ActOnStartOfFunctionDef` 等建 `DeclContext` | DeclContext 由 Sema 持久持有 | `m_contexts` + `seedNameScopes` 重灌 | clang 只建一次；本仓"解析期一次 + 分析期一次" |
| `LookupResult` 的 `NotFound` | 找不到时保留原拼写做诊断 | 适配器的 `return spelled` | 无候选建议 |

★ clang 里"限定名是不是命名空间"根本不是判断题：`DeclContext` 类型一样，查找算法也一样。
本仓早期之所以退化成"猜前缀"，是因为**只有类有自己的表**；现在表里命名空间与类同形
（`NameInfo` + `scopePath`），判断也跟着消失了。

## 5 可复现实验

```bash
cd /root/cppproject/mycompiler && ./build.sh

# ① 命名空间限定的自由函数 + 全局变量（修前靠兜底扫描，现在走表）
cat > /tmp/ns1.cpp <<'EOF'
namespace outer {
    namespace inner { int gv = 5; int helper() { return 4; } }
    int use() { return inner::helper() * 2 + inner::gv; }      // 13
    struct D { int g() { return inner::helper() + inner::gv; } };  // 9
    int useD() { D d; return d.g(); }
}
int main() { return outer::use() + outer::useD(); }            // 22
EOF
./minicc /tmp/ns1.cpp -o /tmp/ns1 && /tmp/ns1; echo "rc=$?"     # 22
clang++-18 -std=c++20 /tmp/ns1.cpp -o /tmp/ns1c && /tmp/ns1c; echo "clang rc=$?"

# ② 换算日志：两种限定者（命名空间 / 类起点）都出现同一种行
./minicc /tmp/ns1.cpp -o /tmp/ns1 2>&1 | grep -E "\[call\] 限定名|\[resolve\] 限定名"

# ③ 补不出来 ⇒ 诊断保留源码拼写（若"算得出就返回"会变成 outer::inner::NoSuch）
./minicc tests/lang/test_basics_59_ns_relative_missing_error.cpp -o /tmp/ns2
#   [ERROR] [Semantic Error] 29:5: Base class 'inner::NoSuch' not found

# ④ 单测 + 突变验证
./build-linux/unit_tests --gtest_filter='ParseScopeCanonical.*:CanonicalScopeSource.*'   # 9 例
./tools/verify-base-class-canon-mutations.sh                                            # 4 条判据
```

## 6 边界（如实登记）

1. **using 指令 / inline namespace / 别名命名空间不进表**：`namespace ab = a::b;`
   之后写 `ab::C` 仍换不出来。
2. **类模板名的键口径未纳入**：`m_classTemplates` 与名字表是两套键。
3. **种子只灌"引入作用域的名字"**：别名、枚举项、成员名不进表 ——
   它们不是限定名的限定者；若将来要让 `E::value` 之类也走这条链，得先决定
   "枚举是不是作用域"（[dcl.enum]/[basic.scope.enum]）。
4. **基类名仍无独立 `location`**：诊断锚在类声明起点（负例 59 是 29:5 / clang 29:23）。
5. **命名空间内写裸名调用自由函数仍不可见**：`namespace inner { int helper(); int f(){ return helper(); } }`
   ⇒ B37 的旧账（命名空间变量/函数在块作用域不可见），与本条无关。
6. **前导 `::` 只在表层面支持**：`canonical` 能答 `::ns::B`，但端到端未接
   （类型解析那一路仍按原样拼）。

## 7 测试与突变验证

- 单测 `tests/unit/test_parse_scope.cpp` 新增 `ParseScopeCanonical.*` **6 例**：
  ① 双冒号按整对切 ② 首段逐级外溯 ③ 内层遮蔽 ④ 后续段不外溢
  ⑤ 前导 `::` 只查全局 ⑥ 存在性守卫（补不出返回空串，不造名）
- 单测 `tests/unit/test_canonical_scope_source.cpp`（`CanonicalScopeSource.*` **3 例**）：
  ① 命名空间限定的自由函数 ② 命名空间限定的全局变量 ③ 类内方法的起点层
- 集成正例 `test_basics_58_ns_free_function.cpp`（rc=**22**，双对拍 clang；
  自由函数起点与类方法起点同一个程序里各来一次）；
  负例 `test_basics_59_ns_relative_missing_error.cpp`（rc=1，诊断保留 `inner::NoSuch`）。
- 突变验证 `tools/verify-base-class-canon-mutations.sh`：**4 条**，两侧全红：

| 突变 | 单测侧 | 集成侧 |
|---|---|---|
| m1 适配器退化为恒等 | 表级 6 例中的外溯类 + 域级 5 例 + 名字来源 3 例 | 52/55/58 编译失败 |
| m2 首段只试当前层（不外溯） | 表 ①②③、基类域 ①②③④、表达式域 ①② | 52/55/58 编译失败 |
| m3 末段存在性守卫退场 | 表 ④⑤、表达式域 ⑥ | 59 的诊断变成 `outer::inner::NoSuch` |
| m4 切段退化为按单个 `:` | 表 ①②③、基类域 ④、表达式域 ①② | 52/55 失败、58 的值不对 |

★ 两条经验：
1. **m3 的集成观测点必须专门造**：旧的负例（54/56）里"限定者本身就不存在"，
   守卫摘掉后仍走不到造名那一步 —— 只有"限定者存在、末段不存在"的形态
   （59 的 `inner::NoSuch`）能把"诊断里出现用户没写过的名字"照出来。
2. **判据搬家要连测试一起搬**：本批把判据从 Sema 挪进表，单测就从"看日志里的换算行"
   升级成"直接测表的答案"（`ParseScopeCanonical`），域级用例只负责证明"接线正确"。

## 8 真实版多做了什么、为什么

- **DeclContext 而非字符串路径**：clang 的查找结果是声明指针，路径概念根本不存在；
  本仓用字符串路径拼登记名，才需要"路径要带尾 `::`"、"起点层链怎么退"这些约定。
- **名字表与作用域表是同一张**：clang 里 Scope（解析期可见性）与 DeclContext
  （持久容器）是两种结构、两个生命周期；本仓把它们压进一个类（活栈 + 持久上下文），
  好处是 rule 只有一份，代价是"谁在什么时候灌"必须显式说明（§3.3）。
- **using 指令 / 重载集**：clang 的 `LookupResult` 会带回一整个声明集并做重载决议；
  本仓的 `canonical` 只回答"名字怎么写"，重载决议在 `inferCall` 里另做（learn/67）。

## 9 演进记录

- 2026-11-29：本篇落地（BUGS.md **B79**）。
  起点是用户看完 learn/69 后问的那句「**`semantic_analyzer.cpp:801` 这个方法里面对于
  前面是 ns 的解析成全限定名了吗，怎么看着还是没有**」—— 实测：类与静态成员能答，
  命名空间限定的自由函数 / 全局变量答不出（靠兜底扫描才过）。用户随后给出方向：
  「**参考 `parser.cpp:47` 这种方式，是不是可以所有的注册方式都能解析？**」
  「**返回规范名，你那种属于不断打补丁的方式，很容易绕来绕去的犯错误**」。
  ✓ 于是判据整体搬进 `ParseScopeTable::canonical`，`registeredClassName` 删除；
  换表之后 **9 个既有单测立刻红**（它们另起 Sema 分析），这才暴露出第二个病灶：
  作用域事实只活在解析它的那个 Sema 里 ⇒ 补 `seedNameScopes`（AST → 表）。
  沿途撞出切段 bug（单个 `':'` 切出空段），并入本批修掉。
- 同批澄清：诊断文案 `（嵌套类的可见名 ≠ 登记名）` 在命名空间限定场景下不准确，
  统一成 `（可见名 ≠ 登记名）`（32 / 58 两份基线有意漂移，行为不变）。
