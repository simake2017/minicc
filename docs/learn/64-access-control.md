# 64. 访问控制：private / protected 的唯一判据落在【使用点】

> 定位：**谁能看一个成员**——这条规则今天在 minicc 里从来不存在（`AccessModifier`
> 只在 parser 里写、在 AST 里存，全仓没有一处读它做判定）。本批按标准的形状把它补齐，
> 并且刻意让判据只有一处。
> 标准：[class.access]/1（naming class、成员对同类可见）、[class.access]/4（使用点）、
> [class.protected]/1、[class.access.nest]/1（C++11 嵌套类）。
> 关联：[作用域即身份](49-scope-qualified-names.md)、[嵌套类的构造身份](62-nested-class-ctor-identity.md)、
> [名字可见性裁决下沉 Sema](48-name-visibility-in-sema.md)。

## §0 定位与能力清单

| 形态 | 修前 | 修后 |
|---|---|---|
| `class A{int v; public: A(){v=1;}}; int main(){ A a; return a.v; }` | **rc=0 静默通过**，运行 rc=1 | 拒收，`'v' is a private member of 'A'`（与 clang 逐字一致） |
| 成员函数里取自己的 private `int g(){ return v; }` | 通过 | **不变**（通过） |
| `struct` 成员默认 public | 通过 | **不变**（通过） |
| `A::s`（private static 数据成员，类外） | 通过（符号表扁平键 `A::s`，绕过类作用域） | 拒收，同一句文案 |
| `a.priv()`（private 成员函数） | 通过 | 拒收，同一句文案 |
| `A::sm()`（private **static** 成员函数） | 通过（走 `m_functionMap` 的扁平键） | 拒收，同一句文案 |
| protected：派生类成员取基类 protected | 通过 | **不变**（放行） |
| protected：类外取 | 通过 | 拒收，`'p' is a protected member of 'B'` |
| 嵌套类取 enclosing 类的 private | 通过 | **不变**（放行，[class.access.nest]/1） |
| `private` / `protected` **继承** | parser 直接拒收（"not implemented"） | **不变**（仍在 §0.5 降级区） |

## 1 理论背景

**① 访问级别只回答"能不能看"，不回答"存不存在"。** 这是本批最容易搞错的一条：
`class A { int v; };` 里那个 `v` **确实存在**——它占布局、有偏移、`sizeof(A)` 含它；
`static int s;` **确实有符号**、有存储、能定名。访问控制是**取用**这一侧的规则
（[class.access]/1 讲的是 "a member of a class can be … accessed"），
所以它必须落在**使用点**，不能落在定义登记上。

若反过来做（private 就不登记符号 / 不进布局），同一个类换个访问级别就会让符号
时有时无 —— 链接、查找、模板实例化全部跟着分裂。clang 也是这么切的：
成员挂进 DeclContext（定义登记）时从不看 access，检查由 `SemaAccess::CheckAccess`
在使用点调用。

**② 三条放行规则，其余全拦。** [class.access]/1（同一个类的成员）、
[class.protected]/1（派生类访问基类 protected）、[class.access.nest]/1
（C++11 起嵌套类对 enclosing 类成员享有同等访问权）。

```text
                    ┌─────────────────────────────┐
                    │  取到一个成员的表达式        │
                    │  a.v / a.s / a.m() / A::s    │
                    └──────────────┬──────────────┘
                                   │ 先"决议"（存不存在、在哪个子对象、哪个重载）
                                   ▼
                    ┌─────────────────────────────┐
                    │ checkMemberAccess(声明类,   │  ← ★ 唯一判据
                    │   access, 成员名, 位置)      │
                    └──────────────┬──────────────┘
         public ───────────────────┼─────────────────────────── 放行
         同类（含嵌套类前缀）──────┼─────────────────────────── 放行
         protected + 派生 ─────────┼─────────────────────────── 放行
         其余 ─────────────────────┴──► error: 'x' is a private member of 'A'
```

**③ "私有"是**默认**而不是例外。** `class` 的默认访问级别是 private，`struct` 是 public
（[class.access]/1 末段）。minicc 的 parser 一直忠实记录着这个默认值
（`decl->currentAccess = AccessModifier::Private`），只是从来没人读它 ——
所以这条缺口的影响面是**每一个没写 `public:` 的 class 成员**，不是边角。

**④ 使用方是谁，决定了前三条规则怎么算。** "同一个类的成员"要求知道**当前正在编译
哪个类的成员函数**。本项目恰好已经有这个上下文：`m_currentClassName`
（`analyzeFunctionBody` 在进函数体前设好，`semantic_analyzer.cpp:2616-2622`），
本批直接用它，**不另开一份"当前类"状态** —— 多一份状态就多一处漂移。

## 2 病灶：三层同时缺，缺哪一层都判不动

```text
① 采集  FieldInfo::access            ✅ 有（parser 填了）
        StaticDataMember::access     ✗ 没有 —— 静态分支把 access 变量丢掉了
        FunctionDecl::access         ✗ 没有 —— parseMethodDecl 的形参写成
                                            AccessModifier /*access*/（名字都被注释掉）
② 判据  全仓 AccessModifier 只在 parser 里【写】、AST 里【存】
        ⇒ 没有一处读它做判定
③ 使用点 inferMember 五条查得通路 + inferCall 两条 + inferVar 的限定名通路
        全是"查到就用"
```

修前实测（`tests/lang/test_basics_41_access_control_error.cpp` 的前身）：

```text
class A { int v; static int s; public: A() { v = 1; } int g() { return v; } };
int main() { A a; return a.v; }

clang:  error: 'v' is a private member of 'A'
minicc: rc=0 静默通过，运行 rc=1
```

★ 与 B62（类体 static 成员日志打印空名）同源观察：parser 那条静态分支
`push_back(std::move(sm))` 之后才读 `sm.name` —— 同一条仓促写下的分支把 `access`
也一起丢了。**一处写坏的代码通常会同时丢好几样东西**，所以每样都要单独登记。

## 3 设计决策

### 3.1 判据单点：`checkMemberAccess`

```cpp
void SemanticAnalyzer::checkMemberAccess(const std::string& declClass,
                                         AccessModifier declAccess,
                                         const std::string& memberName,
                                         const SourceLocation& loc) {
    if (declAccess == AccessModifier::Public) return;      // ①
    const std::string& userClass = m_currentClassName;     // 空 = 类外/自由函数
    if (!userClass.empty()) {
        if (userClass == declClass) return;                // ② 同一个类
        if (userClass 以 "declClass::" 为前缀) return;      // ③ 嵌套类（enclosing）
        if (declAccess == Protected && isClassOrBaseOf(userClass, declClass)) return; // ④
    }
    error("'x' is a private member of 'A'", loc);
}
```

**为什么是函数而不是"在每个使用点写个 if"**：判据一旦分成七份，就会像 B56
（成员模板形参表另写一份）那样随时间各自漂移 —— 这是本项目重复踩过的坑。
七处使用点**调用**同一个函数是可以的（那是"同一个答案被引用七次"），
七处各自**实现**判据不行。

### 3.2 使用点七处，各自堵住一条不同的绕行路

| # | 使用点 | 典型源码 | 为什么要单独列 |
|---|---|---|---|
| 1 | `inferMember` type-access 静态名 | `A::s`（在类作用域内） | 先查 `staticConsts` 再查符号表，两条都要过判据 |
| 2 | `inferMember` 限定名成员 | `a.Q::m` | 限定者可能是基类 ⇒ 声明类 ≠ 对象类 |
| 3 | `inferMember` 裸字段 | `a.v` | 主路径 |
| 4 | `inferMember` 对象取 static | `a.s` | 与 `A::s` 是同一成员的另一种写法 |
| 5 | `inferMember` 成员方法 | `a.m` / `a.m()` 的名字解析 | 方法是另一张表（`m_functions`） |
| 6 | `inferCall` 成员方法决议 | `obj.m()` | 重载决议后按选中的声明判 |
| 7 | `inferCall` 函数表 / 冠军分支 | `A::sm()` | 限定调用只经 `m_functionMap` 的**扁平键**，连 `inferMember` 都不经过 |
| 8 | `inferVar` 限定名通路 | 类外的 `A::s` | 静态成员的键是 `A::s`，名字解析直接命中全局符号，**绕过类作用域** |

★ 第 7、8 两处是实测抓出来的：改完前六处后 `A::sm()` 与 `A::s` **仍然放行**。
原因是它们的名字在全局符号表里是**扁平键**（`A::s`、`A::sm`），
名字解析根本不需要经过类作用域 —— 于是"绕过作用域"和"绕过访问控制"是同一件事。
这和 learn/62 里"成员按裸名 define 进全局符号表会静默泄漏"是同一类病灶。

### 3.3 static 的 access 从声明表查，不从符号表查

`Symbol`（`src/sema/semantic_analyzer.h:37`）**故意不加** `access`：

- 符号表回答"这个名字存在吗、它的类型/存储是什么"；
- 声明表（`ClassDecl::staticDataMembers`）回答"这个成员声明成什么样"，access 属于后者。

于是新增 `findStaticDataMember(cls, member, &declClass)`：沿基类链 BFS 查**声明**表，
返回声明指针。找不到 ⇒ 是合成成员（如 `std::false_type::value` 垫片）⇒ 按 public 放行。

★ 分工一句话：**符号表管存在，声明表管可见性，`checkMemberAccess` 是可见性的唯一出口**。

### 3.4 报错只点裸名

`A::sm` / `a.Q::m` 命中时，clang 报的是 `'sm'` / `'m'`，限定者由后半句
`member of 'A'` 表达。所以判据内部统一把限定前缀剥掉再拼文案 —— **文案口径也只留一处**。

## 4 clang 源码对照

| clang 位置 | 干什么 | 本实现位置 | 简化了什么 |
|---|---|---|---|
| `lib/Sema/SemaAccess.cpp` `Sema::CheckAccess` | 访问控制的唯一入口 | `SemanticAnalyzer::checkMemberAccess` | 无 friend、无 "protected 成员必须经派生类对象"（[class.protected]/1 后半句） |
| `lib/Sema/SemaAccess.cpp` `AccessTarget` / `EffectiveContext` | 使用方上下文栈（含 friend 链） | `m_currentClassName` | 只有"当前类"一层，没有 friend / 模板参数上下文链 |
| `lib/AST/DeclAccessPair.h` | access 与声明捆在一起传递 | `FunctionDecl::access` / `StaticDataMember::access` / `FieldInfo::access` | 三个字段各自带，未做 DeclAccessPair 包装 |
| `lib/Sema/SemaExprMember.cpp` `BuildMemberReferenceExpr` | 成员访问决议后调 CheckAccess | `inferMember` 五处 | 位置一致，规则表简化 |
| `lib/Sema/SemaLookup.cpp` `LookupQualifiedName` + `CheckAccess` | 限定名查找后判可见性 | `inferVar` 限定名通路 / `inferCall` 函数表通路 | clang 在查找内部统一判；本项目是按"符号键是扁平的"补两处 |
| `lib/Sema/SemaDeclCXX.cpp` 成员挂进 DeclContext | 定义登记 | `processClassDecl` 登记布局与符号 | **一致**：两边都不看 access |

## 5 可复现实验

```bash
cd /root/cppproject/mycompiler
cmake --build build-linux -j6

# ① 类外取 private 字段 ⇒ 拒收（与 clang 逐字同文案）
cat > /tmp/a.cpp <<'EOF'
class A { int v; public: A() { v = 1; } };
int main() { A a; return a.v; }
EOF
./build-linux/minicc /tmp/a.cpp          # [Semantic Error] 'v' is a private member of 'A'
clang++-18 -std=c++20 -c /tmp/a.cpp -o /dev/null   # error: 'v' is a private member of 'A'

# ② 同类内取 private ⇒ 放行；public 出口 ⇒ 放行
cat > /tmp/b.cpp <<'EOF'
class A { int v; public: A() { v = 1; } int g() { return v; } };
int main() { A a; return a.g(); }
EOF
./build-linux/minicc /tmp/b.cpp -o /tmp/b && /tmp/b; echo "rc=$?"   # rc=1，编译期无报错

# ③ 三条绕行路：`A::s` / `a.s` / `A::sm()` 都必须拒收
cat > /tmp/c.cpp <<'EOF'
class A { static int s; static int sm() { return 1; } public: static int ok() { return 2; } };
int A::s = 5;
int main() { return A::sm(); }
EOF
./build-linux/minicc /tmp/c.cpp          # 'sm' is a private member of 'A'

# ④ 嵌套类取 enclosing 的 private ⇒ 放行（[class.access.nest]/1）
./build-linux/minicc tests/lang/test_basics_40_access_control.cpp -o /tmp/t40 && /tmp/t40; echo "rc=$?"   # rc=0

# ⑤ 单测
./build-linux/unit_tests --gtest_filter='AccessControl.*'          # 10 例全绿

# ⑥ 突变验证（9 条判据，单测 + 集成两侧）
./tools/verify-access-control-mutations.sh
```

## 6 边界（如实登记）

1. **继承访问级别未支持**：`class D : private B` / `protected B` 在 parser 就被拒
   （"not implemented"，`parser.cpp:1416-1426`）⇒ `protected` 只在"本类直接继承
   public 基类的 protected 成员"这一形态下可达。
2. **friend 未支持**：`friend class X;` parser 无此路径 —— 判据里也没有这一条。
3. **protected 的"必须经派生类对象"**（[class.protected]/1 后半句）未做：
   派生类成员可以经**任意** `B*` 取基类 protected 成员，比标准宽松。
   例：`struct D : B { void f(B* p) { p->p = 1; } };` clang 拒、minicc 放。
4. **构造/析构的访问**未检查：`A a;` 而 `A()` 是 private 时应当拒收 —— 那是
   "选构造函数"的调用点判据，与"取成员"不同源，本批不动。
5. **类内裸名**访问（成员函数里直接写 `v`）走 `inferVar` 的名字查找，不经
   `checkMemberAccess`；因此**派生类成员函数裸名访问基类 private 成员不会被拦**。
   这一条与 4 是同一个落点，下一批若做 `inferVar` 的成员查找收口可一并解决。

★ **本批实测顺带撞出的另一个缺陷**（已登记 BUGS.md B68，**未修**）：
`struct B{int p; B(){p=5;} int getp(){return p;}}; struct D:B{}; D d; d.getp()`
⇒ clang 5 / minicc **0** —— 合成的默认构造只建子对象、**不调 `B::B()`**。
撞见它的过程值得记下来：本批的集成用例最初用「基类 protected **字段**」当
protected 访问的载体，minicc 跑出 0 而 clang 跑出 5。写测试能撞出无关的静默缺陷，
这是最近三批里的第二次（B66 也是这么撞出来的）。用例已改用 protected **成员函数**作载体。

## 7 测试与突变验证

- 单测 `tests/unit/test_access_control.cpp`（`AccessControl.*` **10 例**）：
  ① 类外 private 字段被拒（文案断言）② 同类内放行 ③ public / struct 默认放行
  ④ private static 两种写法都拒 ⑤ private static 方法拒 ⑥ protected 派生放行 + 类外拒
  ⑦ 嵌套类取 enclosing private 放行、⑦' 模板实例里 private 仍拦（access 随声明克隆）
  ⑧ ★ 定义登记不看 access（private 字段仍在 `classLayout.fields`、static 仍有全局符号）。
- 集成正例 `tests/lang/test_basics_40_access_control.cpp`（7 个检查点，与 clang 对拍 rc=0）。
- 集成负例 `test_basics_41`（private 字段）/ `42`（private static 数据成员）/ `43`（private 成员函数）
  / `44`（**模板实例**里的 private 成员）—— 四个 rc=1，文案与 clang 逐字相同。
  **四条负例各堵一条不同的绕行路**。
- 突变验证 `tools/verify-access-control-mutations.sh`：**9 条突变**（判据恒放行 /
  删同类放行 / 删嵌套前缀 / 删 protected+派生 / 删 `inferVar` 检查 / 删函数表检查 /
  不采集 static access / 不采集方法 access / 模板克隆不带 access），
  单测侧逐条变红，集成侧同步变红。

★ **第 44 号负例是"补出来的"，值得单记一笔**：m9 第一次跑时单测侧变红、
**集成侧没红** —— 40~43 一个都不碰模板实例，克隆体退回 public 在它们眼里毫无区别。
补上 `Box<int> b; b.priv();`（rc=1，clang 同拒）之后，m9 下它从 rc=1 变 rc=0，
集成侧才真正承重。**每条判据都要问一句「集成侧存在能观测到它的程序吗」**——
单测红了不等于集成侧红了，两侧的观测面不是同一张网。

## 8 真实版多做了什么、为什么

- **friend 链**：`AccessTarget::isFriendOf` 要沿 `EffectiveContext` 与声明作用域
  一路找 friend 声明；本项目连 `friend` 语法都没有。
- **`protected` 的对象条件**（[class.protected]/1）：标准要求 protected 成员必须经
  "派生类（或派生自它）的对象"取，`B* p; p->p = 1;` 在派生类里也是非法的。
  clang 用一个专门的 `AccessTarget` 分支实现；本批简化成"派生关系即放行"。
- **模板上下文**：clang 的访问检查要考虑模板实参替换后的声明来源（哪个类模板的
  哪个成员实例化出这个函数），本项目尚未把"当前类"扩成上下文链。
- **诊断质量**：clang 会补 `note: declared here` 指向声明点；本项目只有一条 error。

## 9 演进记录

- 2026-11-29：本批落地（ROADMAP §0.1 批 0-13，BUGS.md B67）。
  起点是用户的一句追问："`semantic_analyzer.cpp:2166` 这里不需要考虑是不是 public 么？"
  —— 顺藤摸下去发现**全仓没有一处读 `AccessModifier`**，不是那一处漏了，而是整条链没有。
  ★ 过程中自踩两次：`A::sm()` 与 `A::s` 在补完 `inferMember` 五处后**仍然放行**，
  因为它们的名字在全局符号表里是扁平键（`A::s`），名字解析根本不经过类作用域。
  教训与 learn/62 同款：**作用域链上的缺口，最终都会在"可见性"这一层现形**。
  ★ 第二次自踩：突变 m9（克隆不带 access）跑完，单测侧红、**集成侧绿** ——
  40~43 都不碰模板实例。补 44 号负例并单跑 m9 复验（`b.priv()` 从 rc=1 变 rc=0）
  之后才对外声称"9/9 两侧全红"。**先跑出证据，再写结论**。
