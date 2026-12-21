# 81. 类内限定拼写的自引用：injected-class-name 的限定形态

> 定位：`namespace A { struct B { A::B* p; }; }` 在类 `B` 体内用**限定拼写**
> `A::B` 引用自身类，修前命名空间内报 `unknown type name 'A::B'`、嵌套类
> `struct A { struct B { A::B* p; }; };` 更是 `resolveType` 无限递归爆栈（rc=139）。
> 这一批把 `lookupVisibleType` ② 的「自身类」判据从「裸名 + 登记名相等」
> 放宽成「登记名 == 当前类」，限定拼写不再漏进 ③ 的未登记区。
> 读者：`lookupVisibleType` / `resolveType` 类作用域分支 / 类类型登记时机的实现者。
> 审法：先看类类型登记为什么晚于字段解析，再看限定拼写为什么必须靠 ② 认出，
> 最后看日志口径如何保持 B90 的零漂移。
> 语义 oracle 为本机 clang++-18 -std=c++20。

## §0 定位与能力清单

| 写法 | clang | 修前 minicc | 修后 minicc |
|---|---|---|---|
| `namespace A { struct B { A::B* p; }; }` | 合法 rc=0 | ❌ `unknown type name 'A::B'`（rc=1） | **`field: p : A::B*`** |
| `struct A { struct B { A::B* p; }; };` | 合法 rc=0 | ❌ **rc=139**（resolveType 无限递归爆栈） | **`field: p : A::B*`** |
| 方法体内 `A::B tmp;`（类已登记） | 合法 | ✅（走 ③ 查表） | **✅（改走 ②，日志不变）** |
| 三层嵌套 `Outer::Deep::Leaf* self;` 写在 `Leaf` 内 | 合法 | ❌ | **`field: self : Outer::Deep::Leaf*`** |
| 裸名 `B* p;` 写在 `B` 内 | 合法 | ✅ `[sema:self]` | **✅ 不变** |
| `struct A { struct B { A::NoSuch* p; }; };` | rc=1 `no type named 'NoSuch' in 'A'` | rc=1 同文案 | **rc=1 同文案** |

## §1 理论背景

- **injected-class-name**：类名在类作用域内也是成员名（现行草案 `[class.pre]/2`，
  旧稿 `[class]/2`）——`struct B { ... };` 一进类体，`B` 就指这个类自身；
  写成限定形式 `A::B` 同样指向 `B` 本身。
- **[basic.lookup.unqual]/7**：非限定名查找沿作用域链由内向外；限定名
  `[basic.lookup.qual]/1` 逐段在前段落到的作用域里查。
- **类类型登记时机（本仓病灶）**：`processClassDecl` 先解析字段类型
  （`semantic_analyzer.cpp:2380` 附近），再把类登记进 `m_classTypes`（`:2659`）
  与全局符号表（末尾 `m_symbolTable.define`）。于是**在本类字段解析期间**，
  `m_classTypes["A::B"]` 与符号表里都还没有 `A::B`。
- **名字表却已经知道**：Pass 1 之前 `seedNameScopes` 已把命名空间 `A` 与其成员类
  `B` 灌进 `ParseScopeTable`，`canonical("A::B", "A::B")` 本来就能算出登记名
  `A::B`（等于当前类 `m_currentClassName`）。缺的只是 ② 的「自身类」判据
  愿意认这个**限定拼写**——B90 为压掉多余的 `[sema:self]` 日志，给判据加了
  `name == unqualifiedName(cls)` 的裸名要求。
- **clang 对照**：clang 在进入类体前就把类名作为 injected-class-name 放进
  类作用域（`CXXRecordDecl::isInjectedClassName`），查找时 `A::B` 与 `B`
  命中同一个声明，从不依赖"类登记完没有"。

## §2 设计决策

### 2.1 ② 自判据：`registered == cls` 即认自身

`lookupVisibleType` ② 的 while 链里判据改成 `registered == cls && cit->second->classType`：

- **裸名**（`name == unqualifiedName(cls)`）：保持旧形状 —— `level = 1`、
  `isSelfClass = true`，日志 `[sema:self]` 逐字不变。
- **限定拼写**（`name != unqualifiedName(cls)`）：**同一类型本体**，但 `level = 3`。
  复用 `resolveType` 的 level 3 返回路径（`:1228`）：
  - `type->name == 登记名`（符号拼写与登记名一致，如 `A::B` / `Outer::Inner`）
    ⇒ **不打任何日志**，正好保住 B90 的 `N::InnerS` 零漂移；
  - 相对限定拼写（`B::C ⇒ A::B::C`，名字与登记名不同）⇒ 仍打既有的
    `[sema:nested] B::C ⇒ A::B::C`。
- 为什么不新增 `VisibleType` 字段：level 3 分支已经把「hit.type 有值 + 是否打
  `[sema:nested]` 由 type->name 与登记名对比」这条口径写好了，复用它不需要
  再在 `resolveType` 的 level 1 日志分流里加第三态。

### 2.2 限定名分支的防复入守卫

`resolveType` 限定名分支原逻辑：拆 `qualifier` / `member` → `lookupVisibleType(qualifier)`
→ `findMemberType` → `resolveType(m)`。嵌套类自引用修前正是死在这里：
`lookupVisibleType("A")` 命中外层类 `A`，`findMemberType(A, "B")` 找到正在解析的
`B`，再 `resolveType(B 的占位类型 name="A::B")` ⇒ 绕回同一分支无限递归。
主修法（2.1）之后 `A::B` 在 ② 就被认出、走不到这里，但仍补一道守卫：

```cpp
if (m->isClass() && m->name == type->name) return m;
```

成员类的登记名就是本次要解析的名字时，它已经是本类自身的类型对象，直接交出。

### 2.3 为什么既有基线零漂移

原本能过的路径只有两类：裸名自引用（仍走 `[sema:self]`）与类已登记后的
限定自引用（方法体内、或别处写全 `N::C`）。后者旧路走 ③ 的 `registeredType`，
新路走 ② 但同样给 `level = 3` 且 `type->name == 登记名` ⇒ 不打日志 ⇒ 输出逐字节相同。
无关名字（别名 / 嵌套类 / 命名空间类）一律不满足 `registered == cls`，路径不变。

## §3 真实版多做了什么、为什么

| 本实现 | clang 的做法 | 简化/差异 |
|---|---|---|
| 判据 `registered == cls` + 裸名/限定分流日志 | `SemaLookup` 对 `Type::InjectedClassName` 直接命中声明 | 本质同构：唯一入口、同一类型；本仓额外承担日志口径分流 |
| 类类型登记留到 `processClassDecl` 末尾 | 进类体前类名已入作用域（`PushDecl`） | 本仓类型表与名字表分两处，名字表先 seed、类型表后落笔 ⇒ ② 必须兜住自引用 |
| 防复入守卫 `m->name == type->name` | clang 无此问题（查找给出声明指针，不是字符串再解析） | 本仓把名字在 resolveType 里按字符串重新解析，存在绕回风险 |

## §4 clang 源码对照表

| clang 文件:行:函数 | 本实现位置 | 简化了什么 |
|---|---|---|
| `clang/include/clang/AST/DeclCXX.h:1915:isInjectedClassName` | `lookupVisibleType` ② 的 `registered == cls` 判据 | clang 是独立的注入声明节点；本仓用「换算登记名 == 当前类名」识别 |
| `clang/lib/Sema/SemaLookup.cpp:4642`（`Type::InjectedClassName` 作为 `TagType` 参与嵌套名限定） | `lookupVisibleType`（`canonical` 换算 + ② 类作用域链） | clang 的限定名解析成 `NestedNameSpecifier` + 声明指针；本仓按字符串路径查名字表 |
| `clang/lib/Sema/SemaDecl.cpp:checkTypeDeclType`（`FoundRD->isInjectedClassName()` 同一实体判定） | `semantic_analyzer.cpp:resolveType` 限定名分支的防复入守卫 | clang 比声明指针；本仓比登记名字符串 |

## §5 可复现实验命令

```bash
# 正例（rc 应为 31）
./build-linux/minicc tests/lang/test_basics_65_qualified_self_type.cpp -o /tmp/t65 && /tmp/t65; echo $?
clang++-18 -std=c++20 tests/lang/test_basics_65_qualified_self_type.cpp -o /tmp/t65c && /tmp/t65c; echo $?

# 负例（rc 应为 1，诊断含 no type named 'NoSuch' in 'A'）
./build-linux/minicc tests/lang/test_basics_66_qualified_self_missing_error.cpp -o /tmp/t66

# 单测
./build-linux/unit_tests --gtest_filter='QualifiedSelfType.*'

# 突变验证（2/2 两侧必红）
python3 tools/verify-qualified-self-mutations.py
```

关键日志形状（命名空间内限定自名）：

```
[register] class 'A::B'
  field: self : A::B*        ← ② 认出 registered == cls；level 3 静默返回
  field: bare : A::B*        ← 裸名仍走 [sema:self]（见下）
```

## §6 关键过程 ASCII 图

修前（`namespace A { struct B { A::B* p; }; }` 字段解析时）：

```
m_currentClassName = "A::B";  registered = canonical("A::B", "A::B") = "A::B"
        │
        ▼
② 类作用域链：name("A::B") != unqualifiedName("A::B")("B")  ⇒ 判据拒绝
        │
        ▼
③ registeredType("A::B")：m_classTypes 还没登记（:2659 晚于字段解析）
        │                          符号表里也还没有
        ▼
限定名分支 :1244：qualifier "A" 不是类型（是命名空间）⇒ 不命中
        ▼
unknown type name 'A::B'
```

嵌套类形态在「qualifier "A" 是类」时改走 `findMemberType → resolveType("A::B")`
⇒ 绕回同一分支 ⇒ 栈溢出。

修后：

```
② 类作用域链：registered("A::B") == cls("A::B") ✓ 且 classType 已在（:2159）
        │
        ├─ name 是裸名 "B"  → level=1, isSelfClass=true → [sema:self]
        └─ name 是限定 "A::B" → level=3, type=A::B 的 classType
                                  → resolveType 返回处 type->name==登记名 ⇒ 不打日志
```

## §7 边界与观测点

- **Out of Scope**：类模板内的自引用（`template<class T> struct B { B<T>* next; }`
  与 `A::B<T>* next;`）仍是既有的 **rc=139** —— 实例化缓存要等类体替换完才落，
  字段里的 `B<T>` 当场又触发一次实例化形成递归，这是**实例化时机**的问题，
  与名字查找无关，另立一批；`using` 指令 / 内联命名空间 / 别名命名空间；
  基类名 / 静态成员类型的自引用（走同一 ②，随手可用，但未单独建例）。
- **突变观测点**（`tools/verify-qualified-self-mutations.py`，2/2 两侧全红）：
  - `self-requires-bare-name`：判据退回裸名要求 ⇒ 单测 6 例里的限定形态红，
    正例 basics_65 的 `field: self : A::B*` 消失（`has` 模式）。
  - `qualified-self-logs-self`：限定拼写也判 `isSelfClass=true` ⇒ 单测钉住的
    「限定拼写不打 `[sema:self]`」红，正例注入 `[sema:self] A::B`（`has-not` 模式）。
- **基线账**：既有 213 份集成基线**逐字节零漂移**；新增 basics_65（rc=31，
  双对拍 clang）与 basics_66（rc=1），保存后 **215** 份；单测新增
  `QualifiedSelfType.*` 6 例；全量 ctest **587/587** 全绿。

## 演进记录

| 日期 | 变更 |
|---|---|
| 2026-12-18 | 首批落地：`lookupVisibleType` ② 自判据放宽为 `registered == cls`（裸名/限定分流日志）+ 限定名分支防复入守卫；单测 `QualifiedSelfType.*` 6 例、集成 basics_65（rc=31）与负例 basics_66（rc=1）、突变 2/2；基线 213 → 215 份 |
