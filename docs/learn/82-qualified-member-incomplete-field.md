# 82. 限定拼写的类内成员类型 + 不完整数据成员拒收

> 定位：用户指着 `semantic_analyzer.cpp` 的 `typeAliases.find(name)` 追一句
> 「`using C = A::B; A::B::C* c;` 这种 typeAlias 是不是也可以」，顺着查出两件事：
> ① ② 的别名 / 嵌套类分支和 self 一样假设 `name` 是裸成员名，限定拼写落空
> （靠限定名兜底勉强能过、日志口径不对）；
> ② 用户原例 `A::B::C c;`（值成员）实测 **rc=139** —— 它不是缺别名解析，而是
> 缺「非静态数据成员不得为不完整类型」检查，`alignOf` 在自指布局上无限递归。
> 这一批把成员名统一取末段，并补上不完整成员拒收（clang 同款诊断）。
> 读者：`lookupVisibleType` ② 别名/嵌套类分支、`processClassDecl` 字段循环的实现者。
> 审法：先看成员名的末段口径，再看不完整类型的判据（m_classTypes + 前置声明），
> 最后看为什么既有 215 份基线零漂移。
> 语义 oracle 为本机 clang++-18 -std=c++20。

## §0 定位与能力清单

| 写法 | clang | 修前 minicc | 修后 minicc |
|---|---|---|---|
| `namespace A { struct B { using C = A::B; A::B::C* c; }; }` | 合法 rc=0 | rc=0 但日志走 `[sema:nested]`（限定名兜底） | **`[sema:alias] A::B::C 在类 'A::B' 作用域内 ⇒ A::B`** |
| `struct A { using X = int; struct B { A::X* p; }; };` | 合法 rc=0 | rc=0 但走兜底 | **`[sema:alias] A::X 在类 'A' 作用域内 ⇒ int`** |
| `struct A { struct B {}; A::B* p; };` | 合法 rc=0 | rc=0，静默 | **`[sema:nested] A::B 在类 'A' 作用域内 ⇒ A::B`** |
| `namespace A { struct B { using C = A::B; A::B::C c; }; }` | rc=1 `field has incomplete type 'A::B::C' (aka 'A::B')` | ❌ **rc=139**（`alignOf` 无限递归） | **rc=1，同款文案** |
| `struct B { B b; };` | rc=1 `field has incomplete type 'B'` | ❌ rc=139 | **rc=1 `field has incomplete type 'B'`** |
| `struct A; struct B { A a; };` | rc=1 `field has incomplete type 'A'` | ❌ 无此检查 | **rc=1 同款文案** |
| `struct A; struct B { A* p; };` | 合法 | ✅ | **✅ 不变** |

## §1 理论背景

- **[basic.lookup.qual]/1**：限定名逐段在前段落到的作用域里查；`A::B::C` 的
  成员名是最后一段 `C`，限定者是 `A::B`。类内登记的别名键是裸名 `C`，
  **判断"是不是当前类的成员"应与登记名 `cls + "::" + 成员名` 比**，而不是拿
  整个源码拼写去比。这与上一批 self 判据 `registered == cls` 同口径。
- **injected-class-name 的别名**：`using C = A::B;` 在 `B` 内合法，`C` 等价于
  正在定义中的 `A::B`（`[class.pre]/2`；旧稿 `[class]/2`）。
- **[class.mem.general]**：非静态数据成员不得为不完整类型；类在闭合 `}` 之前
  是不完整类型（clang 附注 `definition of 'A::B' is not complete until the
  closing '}'`）。指针 / 引用可以指向不完整类型，不受此限。
- **本仓修前病灶**：字段类型解析在 `processClassDecl` 的中段，类的完整登记
  （`m_classTypes`）在其后；`resolveType` 返回的是空布局占位/自指类型时，
  布局阶段 `alignOf` 沿字段类型递归 ⇒ 自指值成员必然栈溢出。前置声明的类
  在 `m_classTypes` 里有 `isForwardDecl` 的占位类型，也需判为不完整。

## §2 设计决策

### 2.1 ② 成员名取末段

`lookupVisibleType` ② 的 while 链里，别名 / 嵌套类两支统一改为：

```cpp
const std::size_t sepPos = name.rfind("::");
const std::string member = (sepPos == std::string::npos)
    ? name : name.substr(sepPos + 2);
const std::string qualified = cls + "::" + member;
auto ait = cit->second->typeAliases.find(member);
```

- 裸名 `C`：`member == "C"`，行为与旧路径完全一致（零漂移）。
- 限定拼写 `A::B::C` / 相对 `B::C`：`member == "C"`，`qualified == "A::B::C"`，
  命中 `[sema:alias]` 类作用域分支；嵌套类分支同样命中 `[sema:nested]`。
- 守卫仍是 `registered == qualified`：换算登记名必须恰好等于「当前类 + 成员名」，
  不会把别的限定名误认成成员。

### 2.2 不完整数据成员拒收

`processClassDecl` 字段循环里 `resolveType` 之后检查：值类型（剥 const 后）
是类且 `!isCompleteClass(valueType)` 则 `error(...)`：

- `isCompleteClass`：`m_classTypes` 已登记 **且** `m_classDecls[name]` 不是
  `isForwardDecl`。本类自身（字段解析时尚未登记）、正在定义中的外层类、
  仅前置声明的类都判不完整。
- 指针 / 引用不受限（不剥壳就不判）；`static` 数据成员不走这段循环
  （声明期允许不完整，定义期再要求完整）。
- 诊断复刻 clang 的 aka 形态：拼写与解析结果不同时输出
  `field has incomplete type '<拼写>' (aka '<解析名>')`，相同时只输出前者。
  位置锚在类声明（本仓 `Type` 无独立 location 的既有口径）。

### 2.3 为什么既有 215 份基线零漂移

既有测试没有「类内用限定拼写引用自己别名 / 嵌套类」的字段，也没有靠
「容错放行不完整值成员」的用例；裸名别名/嵌套类路径未变，完整类值成员
（如 `struct B { A a; };`）检查通过。新增 basics_67/68 后基线 217 份。

## §3 真实版多做了什么、为什么

| 本实现 | clang 的做法 | 简化/差异 |
|---|---|---|
| 成员名取末段 + `registered == cls::member` | `LookupQualifiedName` 直接落到 `DeclContext*` 查声明 | 本仓用字符串层链换算；末段口径让裸名与限定拼写共用一条判据 |
| `isCompleteClass` 查 `m_classTypes` + `isForwardDecl` | `RequireCompleteSizedType`（`ActOnField` 尾部） | clang 看 `RecordDecl::isCompleteDefinition`；本仓用两表状态近似，已覆盖本类/外层/前置声明 |
| 诊断附 aka | 诊断引擎按 `TypeSourceInfo` 原拼写 + 反糖打印 | 本仓用 `declaredFieldType->toString()` 与解析名对比手工拼 aka |

## §4 clang 源码对照表

| clang 文件:行:函数 | 本实现位置 | 简化了什么 |
|---|---|---|
| `clang/lib/Sema/SemaDecl.cpp:19346:ActOnField` / `:19472`（`RequireCompleteSizedType` → 字段不完整诊断） | `semantic_analyzer.cpp:processClassDecl` 字段循环（`isCompleteClass`） | clang 用 `RecordDecl::isCompleteDefinition()`；本仓用 `m_classTypes` 已登记 + 非 `isForwardDecl` |
| `clang/lib/Sema/SemaLookup.cpp:LookupQualifiedName`（限定名逐段落 `DeclContext`） | `lookupVisibleType` ② 别名/嵌套类分支（`member` 取末段） | clang 直接拿 `CXXRecordDecl` 查成员声明；本仓查 `typeAliases` / `nestedClasses` 名字表 |
| `clang/lib/Sema/SemaDecl.cpp:checkTypeDeclType`（别名原拼写 + 反糖） | 字段不完整诊断的 aka 拼接 | clang 由 `QualType` 的 sugar 保留原拼写；本仓保留 `declaredFieldType` 手工对比 |

## §5 可复现实验命令

```bash
# 正例（rc 应为 3）
./build-linux/minicc tests/lang/test_basics_67_qualified_member_type.cpp -o /tmp/t67 && /tmp/t67; echo $?
clang++-18 -std=c++20 tests/lang/test_basics_67_qualified_member_type.cpp -o /tmp/t67c && /tmp/t67c; echo $?

# 负例（rc 应为 1，诊断含 field has incomplete type 'A::B::C' (aka 'A::B')）
./build-linux/minicc tests/lang/test_basics_68_incomplete_field_error.cpp -o /tmp/t68

# 单测
./build-linux/unit_tests --gtest_filter='QualifiedMemberType.*'

# 突变验证（2/2 两侧必红）
python3 tools/verify-qualified-member-mutations.py
```

关键日志形状（限定拼写别名）：

```
[register] class 'A::B'
  [sema:alias] A::B::C 在类 'A::B' 作用域内 ⇒ A::B
  field: c : A::B*
```

## §6 关键过程 ASCII 图

限定拼写别名的成员名提取：

```
name = "A::B::C"          start = m_currentClassName = "A::B"
        │ canonical(...)
        ▼
registered = "A::B::C"
        │ ② while cls="A::B"
        ▼
member = name.rfind("::") 之后 = "C"
qualified = cls + "::" + member = "A::B::C" == registered ✓
typeAliases.find("C") 命中 → [sema:alias]
```

不完整数据成员：

```
field.type（拼写 A::B::C）──resolveType──▶ Class("A::B")
                                             │
                     m_classTypes 里有没有 "A::B"？ 没有（本类还没登记）
                                             │
                                             ▼
                         error: field has incomplete type 'A::B::C' (aka 'A::B')
```

## §7 边界与观测点

- **Out of Scope**：类模板内自引用（`template<class T> struct B { B<T>* next; };`
  与 `A::B<T>* next;`）仍是既有 rc=139 —— 实例化缓存时机问题，另立一批；
  不完整类型用于函数返回/形参值传递（按 clang 也应拒收，本仓未查）；
  数组元素为不完整类型；`static` 数据成员定义期的完整性检查；
  `enum` 前置声明完整性；诊断位置列号（本仓锚类声明起点，clang 锚字段名）。
- **突变观测点**（`tools/verify-qualified-member-mutations.py`，2/2 两侧全红）：
  - `alias-branch-uses-full-name`：成员名退回完整 `name` ⇒ 单测 8 例中 3 例红，
    正例 basics_67 的 `[sema:alias] A::B::C 在类 'A::B' 作用域内` 消失（`has` 模式）。
  - `incomplete-field-not-checked`：不完整检查退场 ⇒ 单测进程重新栈溢出
    （SIGSEGV，无 gtest FAILED 摘要，脚本以非 0 退出为红），负例 basics_68
    的 `field has incomplete type 'A::B::C' (aka 'A::B')` 诊断消失（`has` 模式）。
- **基线账**：既有 215 份集成基线**逐字节零漂移**；新增 basics_67（rc=3，
  双对拍 clang）与 basics_68（rc=1），保存后 **217** 份；单测新增
  `QualifiedMemberType.*` 8 例；全量 ctest **597/597** 全绿。

## 演进记录

| 日期 | 变更 |
|---|---|
| 2026-12-18 | 首批落地：② 别名/嵌套类分支成员名取末段；字段循环补不完整类拒收（clang 同款 aka 文案）；单测 `QualifiedMemberType.*` 8 例、集成 basics_67（rc=3）与负例 basics_68（rc=1）、突变 2/2；基线 215 → 217 份 |
