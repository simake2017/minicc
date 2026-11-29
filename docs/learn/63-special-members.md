# 63. 隐式特殊成员：拷贝构造 / 移动构造 / 拷贝赋值 / 移动赋值

> 定位：编译器为一个类**默认生成**哪些成员函数，以及"什么时候不能生成、必须发真实调用"。
> 判据只有一个字：**平凡**（trivial）能不能按位复制。
> 标准：[class.copy.ctor]、[class.copy.assign]、[class.prop]、[class.dtor]、[class.ctor]。
> 关联：[引用的别名语义](59-ref-alias.md)、[按值返回与拷贝省略](57-return-class-by-value.md)、
> [作用域即身份](49-scope-qualified-names.md)、[vtable 槽句柄化](54-vtable-slot-handle.md)。

## §0 定位与能力清单

| 形态 | 修前 | 修后 |
|---|---|---|
| 六大特殊成员 | 只生成**默认构造 + 析构** | 六个全生成（拷贝/移动构造 + 拷贝/移动赋值补齐） |
| `struct S{int v; S(){v=1;} S(const S& o){v=o.v+100;}}; S a; S b = a;` | rc=**1**（逐字节复制，用户拷贝构造**从未被调用**） | rc=**101**（与 clang 一致） |
| `struct M{int v; M(){v=2;} M(const M& o){v=o.v+10;}}; struct O{M m;}; O x; x.m.v=5; O y = x;` | rc=**5**（成员拷贝构造被跳过） | rc=**15**（合成的拷贝构造递归调成员的拷贝构造） |
| `S a; S b; b = a;`（S 有用户拷贝构造） | 逐字节复制 | 调合成的 `operator=(const S&)`（同样逐字节，但**有符号、可观测**） |
| 平凡类 `struct T{int x,y;}; T b = a;` | 就地 `rep movsb` | **不变**（`[class.prop]` 说它等价于平凡拷贝构造） |
| 用户写 `S& operator=(const S&)` | parser：`Expected ';' after field declaration` | **不变**（要先做 M0 运算符重载） |

## 1 理论背景

**① 六个特殊成员，编译器默认全给**。[class.ctor]/1（默认构造）、
[class.copy.ctor]/1,5（拷贝构造 `X(const X&)` 与移动构造 `X(X&&)`）、
[class.copy.assign]/2,4（拷贝赋值与移动赋值 `operator=`）、[class.dtor]/1（析构）。
用户写了某一个，只是**抑制**那一个的隐式生成，不是整体关掉。

**② 拷贝与移动在语法上几乎无法区分**：

```text
     X(const X&)   X(X&&)        ← 名字相同（都是本类裸名）、形参个数相同（都是 1）
     operator=(const X&)   operator=(X&&)   ← 连名字都相同
```

唯一的区分是**首形参的引用种类**（`&` vs `&&`）。推进到符号层就是 mangling 必须
带形参类型链，推进到调用点就是"该调哪个"只能由**声明上的标记**回答。

**③ "平凡"是这个问题的判据根**。[class.prop]/1 说一个类**可平凡复制**
（trivially copyable）当且仅当：拷贝/移动构造、拷贝/移动赋值、析构**都平凡**，
而它们平凡的条件是"不是用户提供的，且所有基类与成员也都平凡"。

平凡的拷贝构造**什么都不做**（就是 `memcpy`）—— 所以调用它、内联复制它，**结果必然相同**。
这正是编译器可以省略它的理由，也是本实现"平凡 ⇒ 就地逐字节"的合法性来源。

**④ 旧实现错在哪**：它把"平凡"当成了**默认**，而不是**判据**。
`isTrivialCopy` / `isClassAssign` 两个标志位无条件置位 ⇒ 用户写的拷贝构造被静默跳过。
这不是"少实现了一个特性"，是**判据缺失导致的静默算错** —— 没有任何症状，
测试、日志、用户都不会发现（clang 101，minicc 1，程序照跑）。

## 2 病灶：判据缺席，两个标志位各自宣布"平凡"

```text
   旧路径（修前）：
   ┌─────────────────────────────────────────────────────────────────────┐
   │  Sema: visit(VarDeclStmt)  同类左值 ⇒ isTrivialCopy = true          │
   │        visit(AssignStmt)   同类赋值 ⇒ isClassAssign = true          │
   │  ↑ 两个"无条件"的断言：不问用户写了什么，也不问成员能不能位拷贝      │
   └──────────────────────────────┬──────────────────────────────────────┘
                                  ▼
   ┌─────────────────────────────────────────────────────────────────────┐
   │  CodeGen: rep movsb 整个对象                                        │
   │           ⇒ 用户拷贝构造里的 `v + 100` 一个字都没执行                │
   └─────────────────────────────────────────────────────────────────────┘

   新路径（修后）：
   ┌─────────────────────────────────────────────────────────────────────┐
   │  Sema: isTriviallyCopyable(T)  ── 唯一判据 ──┐                      │
   │     ① 用户声明了析构？                       │                      │
   │     ② 用户声明了任一拷贝/移动构造或赋值？    ├── 任一是 ⇒ 不平凡      │
   │     ③ 有成员/基类子对象不平凡？              │                      │
   └──────────────────────────────┬───────────────┘                      │
                  平凡 ┌──────────┴──────────┐ 不平凡                    │
                       ▼                     ▼                          │
             就地 rep movsb（零漂移）   回填符号 + callq                 │
                                        （特殊成员声明）                │
   └─────────────────────────────────────────────────────────────────────┘
```

实测日志对照（`struct S { int v; S(){v=1;} S(const S& o){ v = o.v + 100; } };`）：

```text
  [special] ★ S::S(const S&) 是用户声明的拷贝构造（[class.copy.ctor]/1）
  [special] ★ S 未声明移动构造 ⇒ 合成 S(S&&)
  [special] ★ S 未声明拷贝赋值 ⇒ 合成 operator=(const S&)
  [special] ★ S 未声明移动赋值 ⇒ 合成 operator=(S&&)
  [ctor] ★ b : S = S ⇒ 调用拷贝构造 S_S_1_constSR（类不可平凡复制）
```

## 3 设计决策

**① 判据单点 `isTriviallyCopyable`**（`SemanticAnalyzer`）。
"这个类能不能按位复制"这个问题全项目只允许一个答案：拷贝初始化的分流、赋值语句的分流、
以及"合成出来的拷贝构造要不要递归成员"，三处读同一次判据。

**② 身份落在声明上：`FunctionDecl::specialKind`**（`include/ast.h`）。
名字与形参个数都分不清拷贝 vs 移动，所以"哪一个"必须**存在声明里**。
用户手写的拷贝/移动构造也在 Sema 里**打同一个标**（按首形参形态，
[class.copy.ctor]/1,5）⇒ 用户版本与合成版本共用一条判据，`findSpecialMember` 只认标记。
★ 这条是本批最容易走偏的地方：若"用户写的"与"合成的"用两套识别办法
（一个按形参形态、一个按标记），迟早会出现"用户版本认不出 ⇒ 再合成一份同签名"
（突变 m6 实测：去掉打标 ⇒ 单测三例同时变红）。

**③ 符号由 Sema 定，CodeGen 只收表**。
`memberMethodSymbolName` 是有状态的（同名同参数个数再挂类型链）：
一旦同类里同时有 `X(const X&)` 与 `X(X&&)`，两者的符号都会变成带类型链的形态
（`X_X_1_constXR` / `X_X_1_XRR`）。CodeGen 若自己拼，拼的是**另一套规则**。
所以 `m_copyCtorSymbol` / `m_moveCtorSymbol` 只是从 `functions` 列表里**收集已定好的名字**
—— 与 learn/54「vtable 槽挂声明句柄」同款思路：别处只引用，别处不算。

**④ 合成函数体交给 CodeGen 按布局展开**。
合成出来的拷贝构造/赋值 `body` 是空块，真正的动作在
`CodeGen::emitDefaultedSpecialMember`：遍历 `ClassLayout::fields`，
类成员 `callq` 它的拷贝构造、标量成员 `rep movsb`。
为什么不写成 AST 语句（`this->m = other.m;`）：形参是引用、返回是引用、
`this` 只有隐式约定 —— 这些在 AST 层都还要额外造节点，而**字段偏移只有 CodeGen 手上有**，
落到布局层展开反倒是一条直线。对照 clang：它反过来做（Sema 建好成员初始化表达式，
`CGClass.cpp:EmitCopyOrMoveConstructor` 再发射），因为它的 AST 已经能完整表达这些东西。

**⑤ `_vptr` 不进逐成员复制**。多态类的 `_vptr` 在偏移 0，字段从偏移 8 起
（布局阶段就把这个空洞留出来了）⇒ 逐字段复制天然跳过 vptr，构造函数分支负责安装它。
若整对象 `rep movsb`，拷进来的就是**源对象**的 vptr —— 同类型时值相同（看似无害），
换到"基类子对象拷进派生对象"这类场景就是灾难。

## 4 clang 源码对照

| clang 位置 | 做什么 | 本实现对应 | 简化了什么 |
|---|---|---|---|
| `lib/Sema/SemaDeclCXX.cpp:14027` `Sema::AddImplicitlyDeclaredMembers` | 逐个调下面四个 Declare* | `synthesizeSpecialMembers` | 只做"有没有 / 合不合成"，不做 `=default`/`=delete` 语义 |
| `Sema::DeclareImplicitCopyConstructor` 等四个 | 建 CXXMethodDecl | `plans` 表 + `make_shared<ConstructorDecl>()` / `FunctionDecl` | 不做 access 检查、`constexpr` 传播、exception spec |
| `AST/DeclCXX.h` `CXXSpecialMemberKind` | 特殊成员种类 | `SpecialMemberKind`（`include/ast.h`） | 只保留拷贝/移动两轴（默认构造/析构沿用旧标志） |
| `AST/Type.h` `Type::isTriviallyCopyableType` | 平凡性判据 | `SemanticAnalyzer::isTriviallyCopyable` | 不看继承的访问性、不看虚析构、不区分 trivial/trivially-copyable 两个档 |
| `lib/CodeGen/CGClass.cpp:EmitCopyOrMoveConstructor` | 发射逐成员复制 | `CodeGen::emitDefaultedSpecialMember` + `emitMemberwiseCopyBody` | 不做 memcpy 优化判定（平凡性在 Sema 已判完） |
| `lib/Sema/SemaOverload.cpp` 的引用绑定规则 | 左值选 `const&`、右值选 `&&` | 调用点**按右值形态**直选（临时对象 ⇒ 移动） | 没有完整 ICS 排序，只有"看形态"一格 |

## 5 可复现实验

```bash
# ① 用户拷贝构造被调用（旧实现 rc=1，现在 rc=101）
cat > /tmp/sm1.cpp <<'EOF'
struct S { int v; S() { v = 1; } S(const S& o) { v = o.v + 100; } };
int main() { S a; S b = a; return b.v; }
EOF
./minicc /tmp/sm1.cpp -o /tmp/sm1 && /tmp/sm1; echo "rc=$?"

# ② 合成拷贝构造递归成员（旧实现 rc=5，现在 rc=15）
#    ★ 手动给 x.m.v 赋值是【故意】的：合成的默认构造目前不递归成员构造
#      （见 §6 边界），`O x;` 里 m.v 是 0 而不是 2 —— 那属于默认构造的缺口，
#      与本批这四个特殊成员无关，别让它盖住这里要验证的"递归复制"。
cat > /tmp/sm2.cpp <<'EOF'
struct M { int v; M() { v = 2; } M(const M& o) { v = o.v + 10; } };
struct O { M m; };
int main() { O x; x.m.v = 5; O y = x; return y.m.v; }
EOF
./minicc /tmp/sm2.cpp -o /tmp/sm2 && /tmp/sm2; echo "rc=$?"

# ③ 看 Sema 的四个合成日志
./minicc /tmp/sm1.cpp -o /tmp/sm1 2>&1 | grep "\[special\]"

# ④ 看符号：拷贝与移动拿到不同的类型链（名字与参数个数都相同）
./minicc /tmp/sm1.cpp -o /tmp/sm1 2>&1 | grep -E "register.*S::S\("

# ⑤ 看合成的函数体（逐成员展开：callq 成员的拷贝构造 + 返回 this）
./minicc /tmp/sm2.cpp -S -o /tmp/sm2.s && grep -A 12 "O_O_1_constOR:" /tmp/sm2.s

# ⑥ 对拍 clang
clang++-18 -std=c++20 /tmp/sm1.cpp -o /tmp/sm1c && /tmp/sm1c; echo "clang rc=$?"

# ⑦ 突变验证（6 条判据，单测 + 集成两侧）
./tools/verify-special-members-mutations.sh
```

## 6 边界（如实登记）

| 边界 | 现状 | 为什么不是"顺手修掉" |
|---|---|---|
| **移动构造/移动赋值的调用点不可达** | 四个函数都生成并发射（符号、日志、汇编全可观测），但没有语法能选中移动版本 | 能写出右值的形态里，`T b = T(x);` 与 `T b = f();` 都走**拷贝省略**（比移动更优，clang 同样如此）；`b = T();` 的空实参构造表达式在 minicc 尚未识别为构造调用 |
| **用户手写 `operator=`** | parser 拒收：`Expected ';' after field declaration` | 要先做 M0 运算符重载（`operator[]` / `operator=` / `operator()` 一起） |
| **模板实例类的特殊成员不合成** | `Box<int>` 仍按位复制 | 实例化路径不经 `processClassDecl`，`isTriviallyCopyable` 查不到声明表就判平凡。修法是把合成抽成公共步骤，在实例化末尾也调一次 |
| **合成的默认构造/析构仍不递归成员** | `struct Inner{Inner(){v=5;}}; struct Outer{Inner m;}; Outer o; o.m.v` ⇒ 0（clang 5） | 这是**默认构造**（六大里第 1 项）的缺口，不是本批四个的缺口；修的机制已经就位（逐成员展开），但要先定"默认构造该调成员的哪个构造函数" |
| **右值引用的完整重载决议** | 调用点按"右值是临时对象"直选，没有 ICS 排序 | 完整实现要 `[over.ics.ref]` 的绑定排序；本批先把"选得对"这条主干打通 |

## 7 测试与突变验证

- **集成**：`tests/lang/test_basics_40_special_members.cpp`（12 个检查点，与 clang 对拍 rc=0）
  —— 用户拷贝构造（初始化两形态）、合成拷贝赋值、递归成员、平凡类零变化、继承字段、多态 vptr。
- **单测**：`tests/unit/test_special_members.cpp`（`SpecialMembers.*` 9 例）
  —— 断言的是**性质**：合成齐四个 / 用户版本被打标不重复合成 / 拷贝与移动符号不同 /
  不可平凡复制 ⇒ `callq` 拷贝构造 / 平凡 ⇒ 就地 `rep movsb` / 类成员递归 `callq` /
  赋值走 `operator=` / vptr 不参与逐成员复制。
- **突变验证**：`tools/verify-special-members-mutations.sh`（6 条判据）
  —— m1 平凡性判据恒真、m2 不合成、m3 函数体不展开、m4 类成员退化位拷贝、
  m5 赋值恒逐字节、m6 用户拷贝构造不打标。**6/6 单测实跑变红**，其中 5 条集成侧同样变红
  （m5 集成侧不可观测：合成的拷贝赋值本身逐字节，结果同值 —— 只能由汇编断言钉住）。

## 8 真实版多做了什么、为什么

| 真实 C++ | 本实现 | 为什么 |
|---|---|---|
| 六个特殊成员由 `AddImplicitlyDeclaredMembers` 按需逐个声明 | ✅ 四个补齐（默认构造/析构原有） | 判据都在 Sema，声明在 Sema，符号也在 Sema —— 一条链只有一个算名字的地方 |
| 平凡性判据 `isTriviallyCopyableType`（含 trivial / standard-layout / trivially-copyable 三档） | ⚠ 只做 trivially-copyable 一档（简化版） | `trivial`（额外要求有平凡默认构造）与 `standard-layout` 与 EBO 一起属于 §0.2 L2 的后续批次 |
| 拷贝/移动的选择由 `[over.ics.ref]` 的引用绑定排序决定 | ⚠ 调用点按"右值是临时对象"直选 | 没有 ICS 排序；本批先把"能选对"打通，排序另立 |
| 用户写的 `operator=` 参与重载决议 | ⬜ 不支持（parser 拒收 `operator=`） | 要 M0 运算符重载（`operator[]` / `operator=` / `operator()` 一批做） |
| `=default` / `=delete` 的显式标记 | ⬜ 未支持 | 解析期没有这条语法；本项目的"合成"一律隐式 |
| 拷贝构造逐成员调成员的拷贝构造（[class.copy.ctor]/9） | ✅ 一样（类成员 `callq`） | 位拷贝会跳过成员自己的逻辑 —— 这是"递归"必须存在的理由 |
| 平凡函数不 odr-use 就不发射代码 | ✅ 一样（平凡 ⇒ 调用点就地复用 `rep movsb`） | 与 clang 的处置一致，也是本批"平凡类零漂移"的根据 |
| 模板实例化时同样生成特殊成员 | ⬜ 未做（实例类仍按位复制） | 实例化路径不经 `processClassDecl`；把合成抽成公共步骤后再在实例化末尾补调 |

## 9 演进记录

| 日期 | 变化 |
|---|---|
| 2026-11-21 | 首版：`SpecialMemberKind` 落在 `FunctionDecl`（用户手写的也按首形参形态打标）；`isTriviallyCopyable` 判据单点；拷贝初始化与赋值两个调用点按平凡性分流；`emitDefaultedSpecialMember` + `emitMemberwiseCopyBody` 按布局逐成员展开；`m_copyCtorSymbol` / `m_moveCtorSymbol` 由 `generate` 从已定名声明里收；单测 9 例 + 集成 1 份（12 检查点）+ 突变 6 条（单测 6/6、集成 5/6 实跑变红） |
