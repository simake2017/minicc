# 67. 限定名的两种口径：源码拼写（可见名）与登记名

> 定位：源码里能写出**短名**（`C`、`B::C`），而类声明表 / 方法表 / 符号表用的键是
> **登记名**（`A::B::C`）。两者只在嵌套类处不等 —— 但这一处不等会撕开三类使用点
> （变量成员访问 / 对象成员访问 / 限定调用）。本批把「可见名 → 登记名」抽成单点
> `registeredClassName`，补齐漏掉的入口，并顺手把限定调用接进类方法表。
> 标准：[basic.lookup.qual]/1（限定名逐段解析）、[basic.lookup.unqual]/7（短名的作用域链）、
> [class.member.lookup]/8（限定名绕过派生类隐藏）、[expr.ref]（非静态成员必须经对象调用）。
> 关联：[作用域即身份](49-scope-qualified-names.md)、
> [嵌套类的构造身份](62-nested-class-ctor-identity.md)、
> [成员名字的作用域边界](66-member-name-scope.md)、BUGS.md B73。

## §0 定位与能力清单

| 形态 | 修前 | 修后 |
|---|---|---|
| `C::w`（在 `A::B::C` 的成员函数里） | rc=1 `Undefined variable 'C::w'` | 通过，解析到同一个字段偏移 |
| `B::C::w`（同上） | rc=1 `Undefined variable 'B::C::w'` | 通过 |
| `A::B::C::w`（同上） | 通过（撞符号表扁平键） | **不变**（通过） |
| `A::sm(5)`（同名不同元数的静态重载） | 选中 `sm()` ⇒ rc=**2** | 按元数选中 `sm(int)` ⇒ rc=5 |
| `D::g() { return B::f(); }`（限定基类，被 D 隐藏） | 取错重载 / 静默降级 | 命中 `B::f` ⇒ 10（clang 同值） |
| `main() { return A::f(); }`（非静态 + 无对象） | **编译通过**，运行错 | 拒收 `call to non-static member function without an object argument` |
| `this->Base::v`（基类子对象限定） | 通过 | **不变**（通过） |
| `N::f()`（命名空间限定） | 通过 | **不变**（通过，不被当成类方法） |

## 1 理论背景

**① 一个名字，三种口径。**

| 口径 | 例子 | 用在哪 |
|---|---|---|
| 源码拼写（可见名） | `C`、`B::C` | 用户能写出来的东西 |
| 登记名 | `A::B::C` | `m_classDecls` / `m_classTypes` / 字段的 `sourceClass` / 方法表键 |
| 裸名 | `C` | 构造函数名（[class.ctor]/1 的注入类名）、方法表里的方法名 |

三个口径之间只有两次换算，而且**方向相反**：

```text
   登记名 ──────── unqualifiedName ───────► 裸名      （learn/62，构造身份）
   登记名 ◄─────── registeredClassName ──── 可见名    （本篇，限定名解析）
```

**② 限定名是逐段解析的**（[basic.lookup.qual]/1）。`B::C` 不是"一个叫 B::C 的名字"，
而是"先在当前作用域里找 `B`，再在 `B` 里找 `C`"。每一段的上下文是**前一段解析出的类**。

这条规则决定了两件事：

- `lookupVisibleType`（只回答"单段名在这里可见吗"）**不能**直接吃 `B::C`；
- 嵌套表存的是**直接**嵌套类 ⇒ `B::C` 里的 `C` 不可能出现在 `A` 的嵌套表里。

**③ 限定调用 = 起点类 + 裸成员名。** `A::sm(5)` 剥掉限定者后是"在 A 的方法表里找
叫 `sm` 且能吃 1 个实参的方法"。而名字表的键是 `类::方法名`（`A::sm`），
**同名不同元数的重载在这个键上互相覆盖** —— 拿它做决议必然选错。

## 2 病灶：同一判据两份实现，只有一份对

```text
                    源码拼写（"B::C"）
                            │
        ┌───────────────────┼────────────────────────┐
        │                   │                        │
   inferVar            inferMember               inferCall
  （类内 Q::m）        （obj.Q::m）              （Q::f()）
        │                   │                        │
   直接当登记名用      直接当登记名用          ✅ lookupVisibleType 换算
        │                   │                        │
        ▼                   ▼                        ▼
   isClassOrBaseOf 判否  判否 ⇒ 掉进裸名兜底    只解析单段 ⇒ `B::C` 仍失败
        │                   │                        │
   Undefined variable  偏移按裸名查（=错）      重载覆盖误选
```

四条实测（全部与 clang 对拍）：

| 形态 | clang | 修前 minicc |
|---|---|---|
| `C::w` / `B::C::w` 在 `A::B::C` 内 | 5 / 5 | `Undefined variable`（rc=1） |
| `A::sm(5)`（`sm()` 与 `sm(int)` 并存） | 5 | **2**（选错重载，静默算错） |
| `A::f()` 非静态、类外、无对象 | rc=1 拒收 | rc=**7**（编译通过，把实参当 this） |
| `c.B::C::v`（v 是 private） | rc=1 拒收 | **静默放行**（访问检查查不到声明） |

★ 前两条是"该通不通"，后两条是"该拦不拦" —— 同一根因的两个方向。

## 3 设计决策

### 3.1 换算单点：`registeredClassName`，逐段解析

```cpp
std::string SemanticAnalyzer::registeredClassName(const std::string& qualifier) {
    std::string result;              // 已解析出的登记名
    std::string rest = qualifier;
    while (true) {
        const auto sep = rest.find("::");
        const std::string seg = (sep == std::string::npos) ? rest : rest.substr(0, sep);
        std::string next;
        if (result.empty()) {
            VisibleType hit = lookupVisibleType(seg);            // 首段：完整可见性规则
            if (!hit.type || !hit.type->isClass()) return qualifier;
            next = hit.type->name;
        } else {
            auto it = m_classDecls.find(result);                  // 后续段：只看嵌套表
            if (it == m_classDecls.end()) return qualifier;
            for (auto& nested : it->second->nestedClasses)
                if (nested->name == result + "::" + seg && nested->classType) {
                    next = nested->name; break;
                }
            if (next.empty()) return qualifier;
        }
        result = next;
        if (sep == std::string::npos) return result;
        rest = rest.substr(sep + 2);
    }
}
```

**为什么找不到时原样返回而不报错**：调用方（`inferVar` / `inferMember` / `inferCall`）
在判定失败后都还有符号表 / 裸名兜底路径（命名空间变量、类外限定名等）。
在这里报错会把合法的兜底路径误伤 —— 判据单点不等于"判据包办诊断"。

### 3.2 内核不动：它们吃登记名是对的

`m_classDecls` / `m_classTypes` / `resolveQualifiedField` / `findStaticDataMember` /
`findMethodInHierarchy` 的键口径**全部保持登记名**。本批只改调用方传参：

| 使用点 | 改动 |
|---|---|
| `inferVar` 类内 `Q::m` | `qualifier` ⇒ `qualifierCls`（**诊断文案仍用源码拼写**） |
| `inferVar` 类外限定名的访问检查 | `findStaticDataMember(registeredClassName(qualifier), ...)` |
| `inferMember` 的 `obj.Q::m` | `qualifier` ⇒ `qualifierCls`（访问检查的声明类同步） |
| `inferCall` 的 `Q::f()` | 内联三行改调单点；**并分解成"起点类 + 裸成员名"** |

★ 诊断文案保留源码拼写是有意的：clang 对 `c.B::C::v` 报的是 `'v' is a private member of
'A::B::C'`（成员名用裸名、类名用登记名），源码拼写只在**位置**上出现。

### 3.3 限定调用接进类方法表：三个入口，一段判决

`inferCall` 的成员判决原先有两个入口（`a.f()` 从对象类型来、类内裸调用 `f()` 从当前类来），
本批加第三个（限定调用 `A::f()` 从限定者来）：

```cpp
if (expr.callee->kind == NodeKind::Member)            // ① a.f()
    memberCallClass = objType->name;
else if (calleeVar && !callQualifierClass.empty())    // ③ A::f()
    memberCallClass = callQualifierClass;
else if (calleeVar && !m_currentClassName.empty()
         && funcName.find("::") == std::string::npos) // ② 类内裸调用 f()
    memberCallClass = m_currentClassName;
```

三个入口之后的**重载决议、成员模板、参数个数诊断、访问检查、引用绑定**全部是同一份。

★ 关键的一步是**把限定名分解开**：

```cpp
if (m_classDecls.count(cls)) {
    callQualifierClass = cls;      // 起点类（登记名）
    funcName = member;             // 裸成员名 —— 方法表里存的就是这个
    if (calleeVar) calleeVar->name = member;
}
```

不分解会怎样：拿 `A::sm` 去 `findMethodInClass` 必然查不到（方法表键是 `sm`）⇒
掉回名字表 ⇒ 重载被覆盖 ⇒ 选错。**这一步之前，限定调用从来没有走过方法表。**

### 3.4 非静态 + 无对象：拒收，而不是发射

```cpp
} else if (!qualifiedCall
           || (!m_currentClassName.empty()
               && isClassOrBaseOf(m_currentClassName, memberCallClass))) {
    expr.callee = makeThisMemberCallee(unqualifiedName(funcName), ...);   // 隐式 this
} else {
    error("call to non-static member function without an object argument", calleeNameLocation());
}
```

- `A::f()` 写在 A（或其派生类）的成员函数里 ⇒ **合法**，改写为 `this->f()`（[expr.ref]）；
- 写在类外 ⇒ 没有 this 可补 ⇒ 拒收（clang 同文案）。

诊断锚点补到**限定名的末段**（`A::f` 里的 `f`），与 clang 位置逐列一致。

## 4 clang 源码对照

| clang 位置 | 干什么 | 本实现位置 | 简化了什么 |
|---|---|---|---|
| `Sema::LookupQualifiedName`（SemaLookup.cpp） | 逐段解析嵌套名限定符，每段以前一段的 DeclContext 为上下文 | `registeredClassName` 的 while 循环 | 没有 DeclContext 树，只走 `m_classDecls` + `nestedClasses` |
| `Sema::ActOnIdExpression`（SemaExpr.cpp） | 名字解析成 `DeclRefExpr` 还是 `MemberExpr` | `inferCall` 的三个入口 | 本实现由 parser 先造 `VarExpr`，Sema 再按名字形态分派 |
| `Sema::BuildCXXMemberCallExpr`（SemaExprCXX.cpp） | 成员调用补隐式 this | `makeThisMemberCallee` | 同 learn/66 |
| `err_member_call_without_object`（SemaExprCXX.cpp 的诊断） | 非静态成员无对象调用 | `call to non-static member function without an object argument` | 一致（文案逐字） |
| `CXXRecordDecl::lookupInBases`（DeclCXX.cpp） | 类成员查找沿基类推进，**找到即停** | `findMethodInClass` 的 BFS | 没有 [class.member.lookup]/8 的歧义判定（`m_classDecls` 已按名唯一） |
| `Sema::CheckAccess`（SemaAccess.cpp） | 访问判据的 `declClass` 取**声明**类 | `checkMemberAccess` 的第一个参数 | 同 learn/64 |

★ 值得一提：clang 的 `lookupInBases` 与"限定者解析"是**两次独立的查找**
（先解析限定者成 DeclContext，再在该上下文里查成员）。本实现把两者放在同一个
`inferCall`/`inferVar` 里，所以更容易把两种口径混着用 —— 本篇的病灶正是这么来的。

## 5 可复现实验

```bash
cd /root/cppproject/mycompiler
cmake --build build-linux -j6

# ① 三种限定拼写等价（修前 C::w / B::C::w 都报 Undefined variable）
cat > /tmp/q.cpp <<'EOF'
struct A { struct B { struct C {
    int w; C() { w = 5; }
    int getOwn()  { return C::w; }
    int getViaB() { return B::C::w; }
    int getFull() { return A::B::C::w; }
} ; }; };
int main() { A::B::C c; return c.getOwn() + c.getViaB() + c.getFull(); }
EOF
./build-linux/minicc /tmp/q.cpp -o /tmp/q && /tmp/q; echo "rc=$?"   # 15
clang++-18 -std=c++20 /tmp/q.cpp -o /tmp/qc && /tmp/qc; echo "clang rc=$?"   # 15

# ② 限定调用按元数选重载（修前选 sm()，得 2）
cat > /tmp/r.cpp <<'EOF'
struct A { static int sm(int x) { return x; } static int sm() { return 2; }
           int g() { return A::sm(5); } };
int main() { A a; return a.g(); }
EOF
./build-linux/minicc /tmp/r.cpp -o /tmp/r && /tmp/r; echo "rc=$?"   # 5

# ③ 非静态限定调用无对象 ⇒ 拒收（修前编译通过、运行 7）
printf 'struct A { int f() { return 7; } };\nint main() { return A::f(); }\n' > /tmp/s.cpp
./build-linux/minicc /tmp/s.cpp -o /tmp/s    # call to non-static member function without an object argument

# ④ 单测
./build-linux/unit_tests --gtest_filter='QualifiedNameCanon.*'     # 8 例全绿

# ⑤ 突变验证（4 条判据，单测 + 集成两侧）
./tools/verify-qualified-name-canon-mutations.sh
```

## 6 边界（如实登记）

1. **类外静态成员的"类外定义"**（`int Q::count = 0;`）走的是**另一条规则**：
   限定者要从全局/当前命名空间查（[basic.lookup.qual]/2），不是从当前类查。
   `processGlobalVarDecl` 那处**未改**（B60/B62 族）。
2. **模板蓝图表**（`m_classTemplates` / `m_aliasTemplates`）的键口径未纳入本批：
   `N::B<int>` 有自己的路径，嵌套类模板的短名限定仍可能查不到。
3. **访问诊断的列号**锚在成员访问表达式，clang 锚在成员名（负例 51：30:17 vs 30:24）。
   文案逐字相同，属既有的锚点口径差异（同 43 号用例）。
4. **`using Base::f;` 拉入的名字**仍不支持，因此"经 using 再限定"不可用。
5. **自由函数重载的符号定名冲突**（`symbol 'f' is already defined`）是**另一个病**
   —— 那是"符号怎么定名"，不是"名字怎么查"，已登记 B74，本批未修。

## 7 测试与突变验证

- 单测 `tests/unit/test_qualified_name_canon.cpp`（`QualifiedNameCanon.*` **8 例**）：
  ① 三种拼写等价 ② 限定调用按元数选重载 ③ 非静态无对象拒收（文案断言）
  ④ 类内限定调用改写为 `this`（断言 **AST 形态**）⑤ 嵌套类限定的访问检查取声明类
  ⑥ 命名空间限定调用不是类方法 ⑦ 限定调用绕过派生类隐藏 ⑧ 类外限定调用走类方法表
- 集成正例 `test_basics_49`（rc=**44**，8 个检查点，与 clang 对拍）；
  负例 `test_basics_50`（rc=1，`call to non-static member function …`，位置 24:15 逐列一致）、
  `test_basics_51`（rc=1，`'v' is a private member of 'A::B::C'`）。
- 突变验证 `tools/verify-qualified-name-canon-mutations.sh`：**4 条突变**，
  单测侧与集成侧**两侧全红**：

| 突变 | 单测侧红的用例 | 集成侧红的依据 |
|---|---|---|
| m1 换算退化为恒等 | ①⑤ | 49 编译失败（rc 34→1） |
| m2 删掉限定调用入口 | ⑦⑧ | 49 编译失败 |
| m3 删掉类内限定调用的隐式 this | ④⑦ | 49 编译失败 |
| m4 访问检查退回源码拼写 | ⑤ | 51 文案从 `'A::B::C'` 变成 `'B::C'` |

★ 两个坑：
1. **m2 与"类内裸调用入口"在类内不可区分** —— 限定者恰好是当前类时，两条入口结果相同。
   必须用**类外**（⑧）或**限定基类**（⑦）的形态才能观测。
2. **负例头注释里的期望文案会被预处理器打进日志**（`[pp] [src-line] <SRC>…</SRC>`）——
   突变脚本的 grep 只看 `^[ERROR]` 行，否则注释命中会被当成"判据成立"。

## 8 真实版多做了什么、为什么

- **完整的 DeclContext 树**：clang 的限定名解析沿 `DeclContext` 走，命名空间、类、
  函数、块都有上下文；本实现只有"当前类 + 当前命名空间"两个字符串，多段限定名
  靠手工逐段找嵌套表。
- **`using` 声明与别名**：`Sema::LookupQualifiedName` 会处理 `using-declaration`、
  `using-directive`、匿名命名空间；本实现全无。
- **重载决议的完整形态**：clang 做 [over.match] 全套（含转换序列、模板偏序）；
  本实现在成员路径上只按"实参个数 + 精确类型"选，限定调用共用这一份。
- **依赖名的两阶段查找**：`typename T::type` 在模板里的限定名解析要分定义点/实例化点
  （[temp.dep.type]），本实现尚未把这条判据接进模板路径（B59 同族）。

## 9 演进记录

- 2026-11-29：本批落地（BUGS.md B73）。
  起点是用户连问三句：`semantic_analyzer.cpp:2641` 的 `m_functionMap[fullName]` 覆盖语义、
  `:3838` 的 `m_currentClassName` 与 `qualifier` 是不是全限定名、以及
  「这两个地方是应该改成全限定还是不需要？」—— 第三问把范围从"一处"扩到"整条链"，
  于是有了"全仓 10 个限定者使用点"的盘点：**内核吃登记名是对的，缺的是调用方那一次翻译**。
  ★ 修的过程中撞出两个新坑：`lookupVisibleType` 只答单段（`B::C` 要走逐段解析）、
  限定调用**从来没走过方法表**（重载在名字表键上互相覆盖）。
  第二个坑的修法暴露出一个测试盲区：m2 突变在类内不可观测 ——
  补了"限定基类"（⑦）与"类外限定调用"（⑧）两例后才两侧全红。
