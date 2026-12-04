# 68. 基类名的两种口径：源码写法与登记名

> 定位：`struct D : Base` 里的 `Base` 是**源码写法**，而类型表查找、基类链 BFS、
> 类图邻接表、CodeGen 的 RTTI 表全都拿它当**登记名**用。两者只在"相对写法"下不等
> （类内的嵌套类、命名空间内的裸名/带段名）—— 于是四类合法程序被拒收：
> `Base class 'X' not found`。本篇把换算收成一处，并在继承循环里**写回 AST**。
> 标准：[class.derived]/1（基类子句按类型名解析）、[basic.lookup.unqual]/7
> （类作用域 → 命名空间链 → 全局的查找顺序）、[namespace.udir]（命名空间名字不注入外层）。
> 关联：[限定名的两种口径](67-qualified-name-canon.md)（本篇是同一根因的第三个域）、
> [作用域即身份](49-scope-qualified-names.md)、[嵌套类的构造身份](62-nested-class-ctor-identity.md)。

## §0 定位与能力清单

| 形态 | 修前 | 修后 |
|---|---|---|
| `struct Outer { struct D : Inner {}; }`（类内相对） | rc=1 `Base class 'Inner' not found` | rc=4（clang 同值） |
| `namespace ns { struct D : B {}; }`（命名空间内裸名） | rc=1 `Base class 'B' not found` | rc=5（clang 同值） |
| `namespace a { namespace b { struct Y : X {}; } }`（跨层裸名） | rc=1 `Base class 'X' not found` | rc=9（clang 同值） |
| `namespace outer { struct D : inner::B {}; }`（带段相对名） | rc=1 `Base class 'inner::B' not found` | rc=7（clang 同值） |
| `namespace ns { struct D : Top {}; }`（继承全局类） | 通过 | **不变**（通过） |
| `struct D : ns::B`（写全） | 通过 | **不变**（通过） |
| `struct D : B`（类外裸名，B 在 ns 里） | 拒收 | **不变**（拒收，不误放行） |
| `namespace ns { struct D : NoSuch {}; }` | `Base class 'NoSuch' not found` | **不变**（诊断仍用源码写法） |

## 1 理论背景

**① 本仓有四种名字口径，本篇说的是第三种。**

| 口径 | 例子 | 谁在用 |
|---|---|---|
| 源码拼写（可见名） | `C`、`B::C` | 表达式里的限定名（learn/67） |
| **源码写法（声明写法）** | `Inner`、`B`、`inner::B` | **`ClassDecl::baseClassNames`** |
| 登记名 | `Outer::Inner`、`ns::B` | 类型表、声明表、符号表的键 |
| 裸名 | `D` | 构造函数名、方法名 |

登记名是**在登记时拼出来的**，拼接规则有两条：

```cpp
processClassDecl:1966     nested->name = decl->name + "::" + nested->name;   // 嵌套类
processNamespaceDecl:1644 cls->name      = m_currentNamespace + "::" + cls->name;  // 命名空间成员
```

而基类子句里的名字**从头到尾没有人拼** —— parser 原样记下来，下游全部按登记名查表。
只要源码写得"相对"，两边就对不上：

```text
   源码：struct Outer { struct Inner{}; struct D : Inner {}; };
                      │                          │
             登记名 Outer::Inner          写法 Inner（没人拼）
                      │                          │
                      ▼                          ▼
         m_classTypes["Outer::Inner"]   m_classTypes.find("Inner") ✗
                                                    ⇒ Base class 'Inner' not found
```

**② 换算顺序就是查找顺序。** [basic.lookup.unqual]/7 规定非限定名从内向外查：
类作用域（含基类）→ 外层类 → 命名空间链 → 全局。基类子句的名字按同一顺序解析，
所以换算也得分两步、按这个顺序：

| 源码写法 | 谁负责 | 怎么答 |
|---|---|---|
| `Inner`（类内嵌套类） | ① 类作用域 | `registeredClassName` → `Outer::Inner` |
| `B`（同命名空间裸名） | ① 或 ② | ① 的命名空间链答得出 `ns::B`；② 是等效后备 |
| `X`（外层命名空间的类） | ① | 命名空间链**逐级外溯** ⇒ `a::X` |
| `inner::B`（带段相对名） | **只能 ②** | 首段 `inner` 是**命名空间**不是类，① 必然落空 |

★ 第四行是关键：`registeredClassName` 的首段必须是**类**（learn/67 的接口约定），
命名空间段它答不了。所以还得有第二步"当前命名空间前缀"。

## 2 病灶

```text
              ClassDecl::baseClassNames（源码写法）
                             │
     ┌───────────┬───────────┼────────────┬──────────────┐
     ▼           ▼           ▼            ▼              ▼
 m_classTypes  m_classDecls  类图邻接表   CodeGen        resolveCtorInitTarget
  .find()      BFS 基类链    children[]  baseClassOf    unqualifiedName 兜底
     │           │              │            │              │
   ✗ 找不到    ✗ 断链         ✗ 挂错根    ⚠️ RTTI 名     ✅ 裸名比，没事
     │
  Base class not found
```

八个消费点里七个要求登记名，只有 `resolveCtorInitTarget`（初始化列表）用
`unqualifiedName(bn)` 兜住了裸名。所以**换算必须发生在这份数据被消费之前** ——
也就是写回 AST。

实测（全部与 clang 对拍）：

| 形态 | clang | 修前 minicc |
|---|---|---|
| 类内相对 | rc=4 | rc=1 `Base class 'Inner' not found` |
| 命名空间内裸名 | rc=5 | rc=1 `Base class 'B' not found` |
| 跨层裸名 | rc=9 | rc=1 `Base class 'X' not found` |
| 带段相对名 | rc=7 | rc=1 `Base class 'inner::B' not found` |

★ 顺带澄清一个容易误判的现象：`struct D : B { int g() { return v; } }`（B 有用户构造、
D 没有）修前 minicc 跑 0、clang 跑 1 —— 那是 **B68**（合成的默认构造不调基类构造），
与本篇无关；加上 `D() : B() {}` 后两边都是 1。

## 3 设计决策

### 3.1 换算单点：`canonicalBaseName`，三步

```cpp
std::string SemanticAnalyzer::canonicalBaseName(const std::string& spelled) {
    // ① 类作用域可见名（嵌套类 + 逐级外溯的命名空间链）
    const std::string viaClass = registeredClassName(spelled);
    if (m_classDecls.count(viaClass)) return viaClass;
    // ② 当前命名空间前缀（首段是命名空间时①必然落空）
    if (!m_currentNamespace.empty()) {
        const std::string viaNs = m_currentNamespace + "::" + spelled;
        if (m_classDecls.count(viaNs)) return viaNs;
    }
    // ③ 都不中 ⇒ 原样（诊断要指向用户写的名字；也绝不放行非法程序）
    return spelled;
}
```

三步各有各的承重，突变验证里一条一条摘过：

| 步骤 | 摘掉会怎样 | 对应突变 |
|---|---|---|
| ① 类作用域 | 类内相对 / 命名空间裸名 / 跨层裸名三类全炸 | m1 |
| ② 命名空间前缀 | 只有带段相对名（`inner::B`）炸 | m2 |
| ③ 原样返回 | 诊断里出现用户没写过的 `ns::NoSuch` | m3 |

### 3.2 写回 AST，而不是每次消费时换算

```cpp
for (size_t baseIdx = 0; baseIdx < decl->baseClassNames.size(); ++baseIdx) {
    decl->baseClassNames[baseIdx] = canonicalBaseName(decl->baseClassNames[baseIdx]);
    const std::string& baseName = decl->baseClassNames[baseIdx];
    ...
}
```

- **为什么写回**：八个消费点分布在 Sema 与 CodeGen 里，任何一处"忘了换"就是
  静默断链（基类方法查不到 ⇒ 报 `no member named`；或更糟，字段偏移算错）。
  写回之后口径唯一。
- **为什么在 Sema 不在 parser**：parser 已无任何名字/作用域事实（Stage 3 全退场，
  learn/52）；且换算依赖 `m_classDecls` 就位。继承循环处三件事刚好都成立：
  `m_currentClassName = decl->name`（`:1937`）、嵌套类已处理（`:1964`）、
  本类已入表（`:1960`）。
- **为什么在 this 不是"在 m_classTypes.find 前换一次"**：那只是修 1988 一处，
  另外五个 BFS 点照样断链 —— 同一判据两份实现的老路（learn/67 的教训）。

### 3.3 不动的那一处

`resolveCtorInitTarget`（初始化列表）用 `unqualifiedName(bn) == init.memberName`
比裸名，换算成登记名后依然成立（`unqualifiedName("Outer::Inner") == "Inner"`），
因此不需要改 —— 它是**唯一**吃裸名的消费点，且自带兜底。

## 4 clang 源码对照

| clang 位置 | 干什么 | 本实现位置 | 简化了什么 |
|---|---|---|---|
| `Parser::ParseBaseClause`（ParseDeclCXX.cpp） | 基类子句只存 TypeSourceInfo，名字**在 Sema 解析** | parser 原样存 `baseClassNames` | 一致（名字解析不在 parser） |
| `Sema::ActOnBaseSpecifier` / `CheckBaseSpecifier`（SemaDeclCXX.cpp） | 用 `Sema::getTypeName` 解析基类名 ⇒ 绑定 `CXXRecordDecl` | `canonicalBaseName` + `m_classTypes.find` | clang 直接绑定声明节点；本实现用登记名做键 |
| `Sema::LookupUnqualified`（SemaLookup.cpp） | 类作用域 → 命名空间链的逐级查找 | `registeredClassName` 的 `lookupVisibleType` | 没有 Scope 链，只有 `m_currentNamespace` + `m_classDecls` |
| `Sema::getNonConfigurableBase` 等 | 基类合法性检查（final、重复基类、不完整类型） | 无 | 本实现只有"找到/找不到" |

★ 值得记的是 **clang 的基类名字从一开始就解析成声明指针**，根本没有"名字口径"问题；
本实现用字符串当键，才需要在几处做口径换算。这是"用名字表代替符号引用"的结构性代价。

## 5 可复现实验

```bash
cd /root/cppproject/mycompiler
cmake --build build-linux -j6

# ① 类内相对基类（修前：Base class 'Inner' not found）
cat > /tmp/q.cpp <<'EOF'
struct Outer {
    struct Inner { int v; Inner() { v = 4; } int base() { return 1; } };
    struct D : Inner { D() : Inner() {} int g() { return base() + v; } };
};
int main() { Outer::D d; return d.g(); }
EOF
./build-linux/minicc /tmp/q.cpp -o /tmp/q && /tmp/q; echo "rc=$?"          # 5
clang++-18 -std=c++20 /tmp/q.cpp -o /tmp/qc && /tmp/qc; echo "clang rc=$?" # 5

# ② 命名空间内裸名 / 带段相对名（修前分别报 'B' / 'inner::B' not found）
cat > /tmp/r.cpp <<'EOF'
namespace outer { namespace inner { struct Q { int r; Q() { r = 7; } }; }
                  struct D : inner::Q { D() : Q() {} int g() { return r; } }; }
int main() { outer::D d; return d.g(); }
EOF
./build-linux/minicc /tmp/r.cpp -o /tmp/r && /tmp/r; echo "rc=$?"          # 7

# ③ 反方向：类外裸名继承命名空间内的类 ⇒ 必须仍拒收
printf 'namespace ns { struct B { int v; }; }\nstruct D : B { int g(){return v;} };\nint main(){ D d; return d.g(); }\n' > /tmp/s.cpp
./build-linux/minicc /tmp/s.cpp -o /tmp/s    # Base class 'B' not found

# ④ 单测
./build-linux/unit_tests --gtest_filter='BaseClassCanon.*'      # 7 例全绿

# ⑤ 突变验证（3 条判据，单测 + 集成两侧）
./tools/verify-base-class-canon-mutations.sh
```

## 6 边界（如实登记）

1. **基类的 `location` 不单独保存**：报错锚在类声明起点（`27:1`），clang 锚在基类名
   （`27:12`）。要精确得给 `baseClassNames` 配一份并行位置数组。
2. **不做"did you mean"**：clang 报 `unknown class name 'B'; did you mean 'ns::B'?`，
   本实现只有一条 `Base class 'B' not found`。
3. **`::ns::B`（前导全局限定）未支持**，`canonicalBaseName` 会把它当普通写法处理。
4. **基类合法性检查全部没有**：`final` 类作基类、重复基类、不完整类型作基类
   （[class.derived]/1 的约束）都不拦 —— 与本篇同源但是另一批。
5. **B43 遗留的"嵌套类作基类"其它面**（vtable 槽、构造调用）未在本篇验证范围；
   本篇只保证**名字能解析到**、继承来的字段/方法可用。

## 7 测试与突变验证

- 单测 `tests/unit/test_base_class_canon.cpp`（`BaseClassCanon.*` **7 例**）：
  ① 类内相对 ② 命名空间内裸名 ③ 跨层裸名 ④ 带段相对名 ⑤ 类外裸名仍拒收
  ⑥ 写全的名字不受影响 ⑦ 换算失败时诊断保留源码写法
- 集成正例 `test_basics_52`（rc=**26**，四类形态合一个程序，与 clang 对拍；
  ★ 其中 `base()` 的裸调用真走到了基类链 BFS 这个消费点）；
  负例 `test_basics_53`（类外裸名，rc=1）/ `test_basics_54`（命名空间内基类不存在，rc=1）。
- 突变验证 `tools/verify-base-class-canon-mutations.sh`：**3 条突变**，两侧全红：

| 突变 | 单测侧 | 集成侧 |
|---|---|---|
| m1 换算退化为恒等 | ①②③④ | 52 编译失败 |
| m2 去掉命名空间前缀 | ④ | 52 编译失败 |
| m3 去掉存在性守卫 | ⑦ | 54 诊断名变 `ns::NoSuch` |

★ 两个坑：
1. **m3 的第一版不可观测**：写成"查不到也拼一个名字"时，负例 53 在全局作用域
   （`m_currentNamespace` 为空）⇒ 拼出来的仍是原样 ⇒ 两边都不红。改成"去掉存在性守卫"
   并把观测点放在**诊断文案**上（54），才两侧全红。
2. 既有 186 份集成用例里**没有一份**用相对基类名 ⇒ 本批是**零漂移**（写回值与源码
   写法逐字相同），这也说明这条缺口此前一个测试都没覆盖到。

> ★ **后续演进（2026-11-29，learn/69）**：本批的换算后来扶正为
> `canonicalQualifiedName`（表达式域与继承域共用），第②步由"只拼当前命名空间整串"
> 扩成**逐级外溯**。上文 `canonicalBaseName` 的三步描述仍然成立，但它现在是一行转发；
> 突变脚本同名文件已扩展到 **4 条**（m2 只拼当前整串 / m4 整档退场，两条都红 ——
> 证明「当前档」与「外溯」各自承重）。详见 [69](69-qualified-name-namespace-chain.md)。

## 8 真实版多做了什么、为什么

- **基类名字解析成声明指针**：clang 的 `CXXBaseSpecifier` 直接持有 `TypeSourceInfo`
  与 `CXXRecordDecl*`，永远不存在"用字符串查表"这一步；本实现用登记名当键，
  才需要在四个域（表达式限定名、基类名、模板名、静态成员名）各做一次口径换算。
- **完整的查找链**：`Sema::LookupUnqualified` 走 Scope 链，每层处理 `using`、
  基类、模板参数作用域；本实现只有 `m_currentClassName` + `m_currentNamespace` 两个字符串。
- **基类合法性检查**：[class.derived]/1 的一整套约束（final、重复、不完整、
  非类不能当基类）clang 集中在 `CheckBaseSpecifier`，本实现一条都没有。

## 9 演进记录

- 2026-11-29：本篇落地（BUGS.md B75）。
  起点是用户在核对 learn/67 的 `registeredClassName` 时，指着
  `semantic_analyzer.cpp:1988` 问「这个地方的基类名字是裸名吗，因为下面注册的时候
  是全限定名」—— 核实后确认 `baseClassNames` 存的是**第三种口径**（声明写法），
  而八个消费点全按登记名读。紧接着用户又问「还一种是 ns { class B{}; class D::B {}}
  这种，是不是会有问题」—— 实测发现命名空间那两形态（裸名 / 带段名）比嵌套类那种
  **更常见**，而且是同一个根因的第二、第三张脸。✓ 用户的两次追问各覆盖了一半的
  影响面，这就是"两问定案"的又一次。
