# 66. 成员名字的作用域边界：一张表、两个入口、一条判决

> 定位：一个成员方法的名字**在哪里可见**、**怎么被找到**、**找到之后怎么发射**——
> 这三件事在本项目里曾经分属三条互不相干的路，于是同一条语义在不同入口下行为不同：
> 类外裸调用成员方法能通过，类内裸调用能通过但参数错位。本批把键空间收成一条判据、
> 把两个入口合并成一段判决、把「裸调用」改写成它语义上等价的 `this->f(...)`。
> 标准：[basic.lookup.unqual]/6（成员名只在类作用域可见）、
> [basic.lookup.unqual]/7（非限定查找先查类作用域含基类，找到即停）、
> [expr.ref]（成员访问）、[class.member.lookup]/8（派生类隐藏）。
> 关联：[作用域即身份](49-scope-qualified-names.md)、
> [嵌套类的构造身份](62-nested-class-ctor-identity.md)、
> [访问控制](64-access-control.md)、[构造函数的身份](65-ctor-decl-identity.md)。

## §0 定位与能力清单

| 形态 | 修前 | 修后 |
|---|---|---|
| `struct A{int f(){return v;}}; int main(){ return f(); }`（类外裸调用） | 编译 rc=**0**，运行 rc=**139 SIGSEGV** | 拒收，`use of undeclared identifier 'f'`（clang 逐字一致） |
| `int x = f;`（类外裸用成员名） | 静默通过 Sema，落到 `[LINK ERROR]` | 拒收，同一句文案 |
| `int g(){ return f(2); }`（类内裸调用，带参） | 通过但**参数错位**（得 1，应为 3） | 通过且正确（改写成 `this->f(2)`） |
| `struct D:B{ int use(){ return pf(4); } }`（派生类裸调用基类方法） | 通过但错（得 0，应为 12） | 通过且正确（得 12） |
| `int g(){ return f(); }`（类内裸调用，无参） | 通过且正确 | **不变** |
| `static int sm(); ... sm(1)`（类内裸调静态方法） | 通过且正确 | **不变**（静态无 this，不改写） |
| `A::sm()`（限定调用） | 通过 | **不变** |
| `a.f()`（对象成员调用） | 通过 | **不变**（与类内裸调用现在共用同一段判决） |

## 1 理论背景

**① 三个问题，三条判据，不许混。**

| 问题 | 标准 | 答在哪 |
|---|---|---|
| 名字在这里可见吗 | [basic.lookup.unqual]/6 | **作用域**：成员名只在类作用域内 |
| 可见的是什么 | [class.member.lookup]/8 | 类方法表（含基类 BFS，找到即停） |
| 能不能用 | [class.access]/1 | 访问控制（learn/64 的 `checkMemberAccess`） |

三者是**串联**的：作用域 → 查找 → 访问。本批之前的缺陷全部出在"作用域"这一层，
而代码里当时只有"查找"和"访问"两层 —— public 成员在类外一路畅通，因为
作用域那层根本不存在。

**② 键空间必须唯一标识声明。** `m_functionMap` 是"名字 → 声明"的表，
它的键**同时**被三种东西使用：自由函数、成员方法、模板实例。当成员方法也写
裸名键（`m_functionMap[decl->name]`）时，同一个键 `f` 被"最后一个注册的声明"占据，
于是"类外裸调用 `f()`"能查到某个类的方法 —— 名字表替作用域做了它不该做的决定。

对照组：符号表那边早就只登记自由函数（learn/62 修的），判据写得很清楚
——**成员名不进全局名字空间**。函数表这边漏了同一条规则。

## 2 病灶：三条路各自演化

```text
                  ┌──────────────────────────────────────────┐
   修前           │  m_functionMap 键： f / A::f / A_f（三种口径混用）│
                  └───────┬──────────────┬──────────────┬─────┘
                          │              │              │
              inferVar ③   │   inferCall ④ │  inferCall 成员分支
            （名字当值）    │  （裸调用兜底）│  （a.f() 走类方法表，正确）
                          │              │
                   取 it->second    取 it->second
                   的返回类型        直接发射符号
                          │              │
              类外 `int x=f` 通过    类外 `f()` 通过
              诊断落到链接期         运行期 SIGSEGV（this 未传）
```

三条路的实测结果（全部与 clang 对拍）：

| 形态 | clang | 修前 minicc |
|---|---|---|
| `int x = f;`（类外裸用） | `use of undeclared identifier 'f'` | Sema 通过 ⇒ `[LINK ERROR]` |
| `return f();`（类外裸调用，方法不读字段） | 同上 | 编译 rc=0，运行 rc=**100**（`A_f_1` 被当普通函数调） |
| `return f();`（类外裸调用，方法读字段） | 同上 | 编译 rc=0，运行 rc=**139 SIGSEGV** |
| 类内 `f(2)`（带参裸调用） | 3 | **1**（实参错位：`this` 占了 `%rdi`） |
| 派生类 `pf(4)`（裸调用基类方法） | 12 | **0** |

★ 最后两条是**本批修复过程中**才发现的（B72）：它们不是"没做"，而是
"做了但错"——比不做更危险，因为它看起来能用。

## 3 设计决策

### 3.1 键空间：自由函数用裸名，成员方法只用 `类::方法`

```cpp
// registerFunction：删掉 m_functionMap[decl->name] = decl;
m_functionMap[fullName] = decl;   // 自由函数时 fullName == name，已覆盖裸名
```

一行删除，四条路同时变正确：

| 路径 | 变化 |
|---|---|
| `inferVar` 裸名查 | 查不到成员 ⇒ 报 `use of undeclared identifier` |
| `inferCall` ④ 裸名查 | 同上 |
| `inferCall` ⑤ `it == end()` 判"普通查找没有这个裸名" | 语义变准（以前会把成员算进"普通查找"） |
| `A::sm()` 限定调用 | **不受影响**（键是 `A::sm`） |

### 3.2 两个入口，一段判决

类内裸调用与 `a.f()` 的唯一差别是"搜索起点类从哪来"：

```cpp
std::string   memberCallClass;   // 非空 ⇒ 走"类 → 方法表"这条判决
std::shared_ptr<MemberExpr> memberCallee;   // 裸调用时为 null（符号回填走 calleeVar）

if (expr.callee->kind == NodeKind::Member) {          // ① a.f()
    ... memberCallClass = objType->name;
} else if (calleeVar && !m_currentClassName.empty()
           && funcName.find("::") == std::string::npos) {   // ② 类内裸调用 f()
    memberCallClass = m_currentClassName;
}
if (!memberCallClass.empty()) { ...同一段查找与诊断... }
```

这样"重载决议 + 成员模板 + 参数个数诊断 + 访问检查 + 引用绑定"全部**只有一份**，
两个入口共享。★ 如果各写一份，就会像 B56（成员模板形参表另写一份）那样随时间漂移。

**为什么判据是 `funcName` 不含 `::`**：限定调用（`A::sm`）走 fullName 键，
类外限定可见性是另一条规则（[basic.lookup.qual]）；裸名的类内查找才是
[basic.lookup.unqual]/7 管的事。混进来会让"类外的 `A::sm()`"被当成类内裸调用。

### 3.3 裸调用改写成 `this->f(...)`

语义上 `f(2)`（类内）**就是** `this->f(2)`。但 AST 里它是一个 `VarExpr` callee，
而 CodeGen 对 `VarExpr` callee 按**普通函数**发射 —— 实参从 `%rdi` 起，
被调方的第一个参数位置却是 `this`：

```text
调用点（VarExpr callee）：   %rdi = 2            ← 实参
被调方 A::f(int) 的定义：     %rdi = this, %rsi = 2
                            ⇒ x 读到 this 的值，结果错但不能察觉
```

修法是把 callee 改写成 `MemberExpr(this, "f")`，让 CodeGen 走它本来就支持的
成员调用发射路径（`this -> %rdi`、实参右移）。**没有在 CodeGen 里加特判** ——
判据还是"成员访问就用成员访问的发射规则"，Sema 只负责把语义等价的形态摆正。

| 情形 | 是否改写 | 为什么 |
|---|---|---|
| 非静态成员方法，类内裸调用 | ✅ 改写成 `this->f` | 需要传 this |
| 静态成员方法，类内裸调用 | ❌ 不改写 | 没有 this，普通函数调用约定一致 |
| `a.f()` / `this->f()` | 本来就是 MemberExpr | 无需改写 |

## 4 clang 源码对照

| clang 位置 | 干什么 | 本实现位置 | 简化了什么 |
|---|---|---|---|
| `Sema::LookupName` / `LookupUnqualified`（SemaLookup.cpp） | 非限定查找：类作用域 → 外层，类作用域找到即停 | `inferCall` 的 `memberCallClass = m_currentClassName` 入口 | 没有完整的 Scope 链，用 `m_currentClassName` 单层 + 基类 BFS |
| `Sema::DiagnoseEmptyLookup`（SemaExpr.cpp） | 查找失败的诊断 | `error("use of undeclared identifier '{}'")` | 一致（文案逐字） |
| `Sema::BuildCXXMemberCallExpr`（SemaExprCXX.cpp） | 成员调用补隐式 this | `makeThisMemberCallee` 改写 | clang 在 BuildCall 阶段补，本实现在 Sema 里换 AST 节点 |
| `Sema::ActOnIdExpression` → `DeclRefExpr` vs `MemberExpr` | 名字解析成引用还是成员访问 | 同上 | 本实现是"先当裸名找，找到方法后再改成成员访问" |
| `CodeGenFunction::EmitCall`（CGExpr.cpp） | 按 callee 形态决定要不要传 this | `codegen` 的 MemberExpr callee 分支 | 一致 |

## 5 可复现实验

```bash
cd /root/cppproject/mycompiler
./build.sh            # ★ logdiff 用的是根目录 ./minicc，不是 build-linux/minicc
                      #   （踩过一次：只 cmake --build 会留下旧二进制，基线存成旧结果）

# ① 类外裸调用成员方法 ⇒ 拒收（修前编译 rc=0、运行 SIGSEGV）
cat > /tmp/a.cpp <<'EOF'
struct A { int v; A() { v = 7; } int f() { return v; } };
int main() { return f(); }
EOF
./minicc /tmp/a.cpp          # use of undeclared identifier 'f'
clang++-18 -std=c++20 -c /tmp/a.cpp -o /dev/null   # 同文案

# ② 类外裸用成员名 ⇒ 拒收（修前落到链接期）
cat > /tmp/b.cpp <<'EOF'
struct A { int f() { return 1; } };
int main() { int x = f; return x; }
EOF
./minicc /tmp/b.cpp          # use of undeclared identifier 'f'

# ③ 类内裸调用（带参 / 派生类裸调用基类方法）⇒ 正确
cat > /tmp/c.cpp <<'EOF'
struct B { int pf(int x) { return x * 3; } };
struct D : B { int use() { return pf(4); } };
struct A { int f(int x) { return x + 1; } int g() { return f(2); } };
int main() { D d; A a; return d.use() + a.g(); }   # 12 + 3 = 15
EOF
./minicc /tmp/c.cpp -o /tmp/c && /tmp/c; echo "rc=$?"    # rc=15

# ④ 单测
./build-linux/unit_tests --gtest_filter='MemberNameScope.*'     # 5 例全绿

# ⑤ 突变验证（3 条判据，单测 + 集成两侧）
./tools/verify-member-name-scope-mutations.sh
```

## 6 边界（如实登记）

1. **类内裸调用只查"当前类 + 基类链"**：[basic.lookup.unqual]/7 还要继续查外层
   命名空间/全局。本实现的类内入口找不到时**会落回**后续的普通查找路径，行为等价，
   但"类作用域找到即停、隐藏外层"的**隐藏规则**只在 `findMethodInClass` 内部，
   跨命名空间的隐藏未覆盖。
2. **`using Base::f;` 拉入的名字**仍不支持（既有边界），因此"拉入后裸调用"不可用。
3. **成员函数的地址**（`&A::f`）未支持 —— `inferVar` 的函数名兜底只回答返回类型。
4. **`this` 的 cv 限定**（const 成员函数里 this 是 `const T*`）不影响本批判据，
   但改写时构造的 `this` 一律是 `T*`（与既有的 `this->f()` 实现一致）。
5. 访问控制（learn/64）与本批是**串联的两层**：本批修的是"名字可不可见"，
   可见之后的 private/protected 判定仍由 `checkMemberAccess` 负责，两者不互相替代。

## 7 测试与突变验证

- 单测 `tests/unit/test_member_name_scope.cpp`（`MemberNameScope.*` **5 例**）：
  ① 类外裸调用拒收（文案断言）② 类内裸调用发射类内方法符号
  ②' ★ 类内裸调用被改写成 `this->f`（断言 **AST 形态**：`callee->kind == Member`，
  比断言汇编文本稳）③ 派生类裸调用命中基类方法
  ④ 同名自由函数与成员并存时，类外裸调用发射的是**自由函数**。
- 集成负例 `test_basics_46`（类外裸调用）/ `47`（类外裸用成员名）—— rc=1，文案位置双对拍 clang。
- 集成正例 `test_basics_48`（类内裸调用 + 派生类裸调用基类方法 + 限定静态 + 对象成员调用，
  rc=**23**，与 clang 对拍）。
- 突变验证 `tools/verify-member-name-scope-mutations.sh`：**3 条突变**
  （m1 恢复裸名键 / m2 删类内裸调用入口 / m3 删 `this->` 改写），两侧全红。
  ★ m3 的集成侧判据必须看**运行** rc（23 → 10），编译 rc 照样是 0 ——
  错的是实参位置，只有跑起来才现形。

## 8 真实版多做了什么、为什么

- **完整的 Scope 链**：clang 的 `LookupUnqualified` 沿 `Scope` 链逐层查，
  每层都要处理 `using`、友元、模板参数作用域；本实现只有"当前类 + 基类 BFS"。
- **两阶段查找**：模板定义点与实例化点的非限定查找必须分开做
  （[temp.dep.candidate]）；本实现尚未把这条作用域判据接进模板路径。
- **`DeclRefExpr` 与 `MemberExpr` 的生成时机**：clang 在 `ActOnIdExpression`
  就知道名字是成员，直接造 `MemberExpr`；本实现是先造 `VarExpr`、
  语义阶段找到方法后再改写 —— 少一次回溯，但要求改写点必须完整。
- **诊断质量**：clang 会补 `note: must use 'this->f' to call member function`。

## 9 演进记录

- 2026-11-29：本批落地（BUGS.md B70/B71/B72）。
  起点是用户在核对 `registerFunction` 时连问两句：「一个类有多个同名方法怎么办，
  或者其他的类有重名方法」「`semantic_analyzer.cpp:3948` 这些地方不是直接使用了？」——
  第一句让我盘了 `m_functionMap` 的键空间，第二句直接指出了**我只经名字表、
  不经重载决议**的那条路径（我当时还断言过"目前没有这种路径"，当场被打脸）。
  顺着把 7 个读写点全部盘完，问题收敛到一行：`m_functionMap[decl->name] = decl;`。
  ★ 修的过程中又撞出 B72（类内裸调用带参错位）—— **改对了路径不等于改对了语义**：
  把入口合并到类方法表之后，编译通了、符号也对了，但实参仍然错位，
  因为 CodeGen 看的是 callee 的**形态**，不是它的名字。
