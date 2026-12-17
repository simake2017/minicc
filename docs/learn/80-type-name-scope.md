# 80. 类型名解析收口到作用域表：声明语境起点 + 模板名换算

> 定位：模板实例化在 `main`（全局）里按需触发时，字段 / 方法体里的短名类型
> （`C`、`Inner`）解析失败，而注册侧符号表键是全限定名（`N::C`、`Outer::Inner`）；
> 命名空间内短名模板 id `D<int>` 也报 `no template named 'D'`。
> 这一批把 `lookupVisibleType` 的内核从「按运行期 `m_currentNamespace` 拼串猜」
> 换成 `ParseScopeTable::canonical` 的桌子规则，起点由声明语境显式给出。
> 读者：`resolveType` / `lookupVisibleType` / `ParseScopeTable` / 模板实例化的实现者。
> 审法：先看声明语境与运行期状态的区别，再看模板名与类型名为何用同一换算，
> 最后看为什么所有既有 211 份基线逐字节零漂移。
> 语义 oracle 为本机 clang++-18 -std=c++20。

## §0 定位与能力清单

| 写法 | clang | 修前 minicc | 修后 minicc |
|---|---|---|---|
| `namespace N { struct C{}; template<class T> struct D { C c; }; }` + `N::D<int>`（q1） | 合法 rc=5 | ❌ `unknown type name 'C'` | **`field: c : N::C`** |
| 两层命名空间 `A::B::C` + `A::B::D<int>` 字段短名 `C`（r4） | 合法 rc=5 | ❌ 同上 | **`field: c : A::B::C`** |
| `Outer { struct Inner{}; template<class T> struct D { Inner i; }; }`（r1） | 合法 rc=3 | ❌ `unknown type name 'Inner'` | **`field: i : Outer::Inner`** |
| 命名空间模板类方法体里短名 `C local;`（r2） | 合法 rc=3 | ❌ 同上 | **合法** |
| 字段写全 `N::C`（r3） | 合法 rc=5 | ✅ rc=5 | **rc=5（不变）** |
| 命名空间内短名模板 id `D<int> d;`（s2） | 合法 rc=3 | ❌ `no template named 'D'` | **实例化成功** |
| 模板实例内嵌套类短名 `E e;`（e2） | 合法 rc=7 | ❌ | **`field: e : N::D_int::E`** |
| 模板实例类内别名短名 `using X = C; X c;`（e3） | 合法 rc=4 | ❌ | **`field: c : N::C`** |

## §1 理论背景

- **[basic.lookup.unqual]/7**：非限定名字查找沿作用域链**由内向外**、首命中即停；
  模板类定义里的短名 `C` 是在**声明所在的那层**（`N::`）解析，不是在实例化触发点
  （`main` 的全局作用域）解析。[basic.lookup.qual]/1：限定名的后续段只在前一段
  落到的层里查，不外溢。
- **声明语境 vs 运行期状态**：旧 `lookupVisibleType` 用成员变量 `m_currentNamespace`
  拼候选名 —— 它回答的是"现在编译到哪"，而不是"这个名字的声明在哪"。
  模板实例化是 on-demand 的：在 `main` 里写 `N::D<int> d;` 时，`m_currentNamespace`
  是空串，克隆类名却已经是 `N::D_int`。于是短名 `C` 永远拼不出 `N::C`。
- **clang 对照**：clang 的每个声明持 `DeclContext*`（词法上下文），查找从声明的
  DeclContext 沿 parent 链上走 —— 从未有"运行期全局变量"参与名字解析。
- **编译原理对应物**：名字表是一张「登记名 → 种类 + 子作用域路径」的表；
  换算是「拼写 + 起点路径 → 登记名」的**纯函数**，正确性只取决于表内容与起点，
  与实例化嵌套调用栈无关。

## §2 设计决策

### 2.1 `lookupVisibleType` 内核改调 `ParseScopeTable::canonical`

- 起点 `start = m_currentClassName.empty() ? m_currentNamespace : m_currentClassName`
  （声明语境：在类实例里就是类登记名 `N::D_int`，在命名空间里是 `N`）。
- `canonical(name, start)` 的层链按段修剪：`N::D_int` ⇒ `["N::D_int::", "N::", ""]`；
  `Outer::D_int` ⇒ `["Outer::D_int::", "Outer::", ""]`。即使克隆类本身不在表里，
  外层命名空间 / 外层类那一层已由 `seedNameScopes` 填好，短名就能命中登记名。
- 返回值仍装回 `VisibleType`（`level/scope/isSelfClass/isNestedClass/raw`），
  既有 `[sema:self]` / `[sema:nested]` / `[sema:alias]` / `[resolve]` 日志逐字不变。
  - 类作用域分类要求 `name == unqualifiedName(cls)`（旧口径：只认裸名），
    防止 `N::InnerS` 在 `N::InnerS` 内部被误判成 `isSelfClass` 多打日志。
  - **遮蔽**：非类作用域命中前先查符号表 `m_symbolTable.lookup(name)`，
    若最近的是非类型符号（局部变量/形参），返回空 —— 保住 B37
    `ShadowedByLocalVariable`（局部 `int S` 遮蔽全局类 `S`）。
  - 表里查不到时保留旧符号表兜底（内置 std shim 等未 seed 的名字）。

### 2.2 表补齐：别名 + 实例作用域

- `seedNameScopes` 新增 `TypeAlias`（命名空间/全局别名）与 `aliasTemplate`（别名模板）。
- `seedClassScope` 新增类内 `typeAliases` 名字登记。
- `ParseScopeTable::declareInPath(path, name, bits, scopePath)`：按**登记路径**
  补登名字（不改当前作用域栈）。
- `registerClassScopeNames(cls)`：在 `processClassDecl` 里把类的嵌套类 / 类内别名
  补登进 `cls->name + "::"` 层；克隆实例 `N::D_int` 没经过解析期 `openScope`，
  靠它补齐 —— 这是 e2/e3 能工作的原因。

### 2.3 模板名走同一换算

`resolveType` 的模板 id 分支（`D<int>`）与裸模板名分支，先做
`tplName = canonicalQualifiedName(type->name)`，再查 `m_classTemplates` /
`m_aliasTemplates`（键是全限定名）。模板模板实参名同路换算。诊断文案仍写
用户源码拼写（`no template named 'D'`），不把内部登记名泄露给用户。

### 2.4 为什么既有 211 份基线零漂移

对原本能过的形态，新路径与旧路径给出同一类型/同一 `level`/同一日志：
- 正常类内 / 命名空间内解析：`canonical` 层链命中与旧拼串一致的登记名，
  `level` 用「命名空间链候选 == 登记名」判定，level 2 日志原样。
- 相对限定名 `B::C`（basics_51）：旧路径落进末尾的嵌套名分支并打
  `[sema:nested] B::C ⇒ A::B::C`；新路径在 level 3 返回处补打同一行。
- 局部变量遮蔽：保留符号表遮蔽检查。

## §3 真实版多做了什么、为什么

| 本实现 | clang 的做法 | 简化/差异 |
|---|---|---|
| 显式 `startPath` + 层链外溯 | 声明持 `DeclContext*`，查找沿 parent 链 | 本质同构：起点是声明语境，不是运行期状态 |
| 一张 `ParseScopeTable` 同时答「是什么」与「登记名」 | `LookupUnqualified` + `LookupQualifiedName` 走 `Scope`/`DeclContext` | 本仓把类型名/类别名/模板名都走这条换算 |
| `declareInPath` 补登实例作用域 | 实例化在 clang 里生成真实 `CXXRecordDecl` 与其 DeclContext | 本仓克隆类不经过解析期 `openScope`，必须显式补表 |
| 名字表不认识时退回符号表字面查 | clang 无此兜底（全部声明在 DeclContext 里） | 内置 std shim 等尚未 seed 的对象需要过渡兜底 |

## §4 clang 源码对照表

| clang 文件:行:函数 | 本实现位置 | 简化了什么 |
|---|---|---|
| `clang/lib/Sema/SemaLookup.cpp:LookupUnqualified` | `semantic_analyzer.cpp:lookupVisibleType`（`ParseScopeTable::canonical`） | clang 沿 `Scope` 链逐层查 IdentifierResolver；本仓用 `startPath` 的层链查名称表 |
| `clang/lib/Sema/SemaLookup.cpp:LookupQualifiedName` | `parse_scope.cpp:canonical`（后续段不外溢） | clang 落到 `DeclContext` 直接查；本仓链 `scopePath` 字符串 |
| `clang/lib/Sema/SemaDecl.cpp:PushOnScopeChains` / `Scope.h` | `ParseScopeTable::declareInPath` / `seedNameScopes` | 本仓实例作用域是程序内部造路径，需手动补登 |
| `clang/lib/Sema/SemaTemplate.cpp:CheckTemplateIdType` | `resolveType` 的 `tplName` 换算 | clang 用 `TemplateName` 表示模板名；本仓用登记名字符串查蓝图表 |

## §5 可复现实验命令

```bash
# 新集成用例（rc 应为 127）
./build-linux/minicc tests/tmpl/test_tmpl_88_type_name_scope.cpp -o /tmp/t88 && /tmp/t88; echo $?
clang++-18 -std=c++20 tests/tmpl/test_tmpl_88_type_name_scope.cpp -o /tmp/t88c && /tmp/t88c; echo $?

# 负例（rc 应为 1，诊断含 unknown type name 'NoSuch'）
./build-linux/minicc tests/lang/test_basics_64_type_name_scope_unknown_error.cpp -o /tmp/t64

# 单测
./build-linux/unit_tests --gtest_filter='TypeNameScope.*'

# 突变验证（3/3 两侧必红）
python3 tools/verify-type-name-scope-mutations.py
```

关键日志形状（q1）：

```
[instantiate:class] ★ on-demand instantiation: N::D<int>
  [instantiate:name] 'N::D_int' → 汇编符号前缀 'N::D_int'
  [register] class 'N::D_int'
    field: c : N::C            ← 短名 C 经层链外溯换算成 N::C
```

## §6 关键过程 ASCII 图

`N::D<int>` 实例在 `main` 里触发时的层链外溯：

```
m_currentClassName = "N::D_int"（声明语境，克隆登记名）
        │ canonical("C", start)
        ▼
layers: "N::D_int::"  →  "N::"  →  ""     （逐段去尾）
        │                  │
        │                  └─ 查 C：命中 N::C（seed 的命名空间成员）
        └─ 该层无 C（实例作用域没登记过）
        ▼
registered = "N::C"  →  m_classTypes["N::C"]  ⇒ 返回 N::C
```

修前（旧 lookupVisibleType）：

```
m_currentClassName = "N::D_int"  → 类作用域链只查自身名/别名/嵌套类（无 C）
m_currentNamespace = ""（main 里实例化）→ 拼候选 "C" 查符号表（表里是 N::C）✗
⇒ unknown type name 'C'
```

## §7 边界与观测点

- **Out of Scope**：`using` 指令 / `inline namespace` / 命名空间别名不进表；
  命名空间内块作用域裸变量可见性（B37 旧账）；类外定义限定者链（B60 族）；
  函数模板限定名调用；枚举项/成员名进表；模板实例命名方式不变（`N::D_int`）。
- **突变观测点**（`tools/verify-type-name-scope-mutations.py`，3/3 两侧全红）：
  - `start-path-ambient`：起点退回 `m_currentNamespace` ⇒ 单元测试多处红，
    tmpl_88 出现 `unknown type name 'Inner'`。★ 集成侧是 `Inner` 不是 `C`：
    tmpl_88 的 `N::S { D<int> d; }` 在 Pass 1（命名空间 N 语境里）已经先实例化
    `D<int>` 并命中缓存，`C` 恰好借了那次命名空间语境；`E<int>` 里 `Inner`
    才是第一个必须有声明语境才能解析的短名。单元侧 `NamespaceTemplateFieldShortName`
    直接钉住 `C` 的版本。
  - `template-name-not-canonical`：模板名不换算 ⇒ tmpl_88 出现
    `no template named 'D'`。
  - `instance-scope-not-registered`：去掉 `registerClassScopeNames(decl)` ⇒
    实例内嵌套类 / 类内别名短名落空（tmpl_88 出现 `unknown type name 'Inner'`）。
- **基线账**：既有 211 份逐字节零漂移；新增 tmpl_88（rc=127）与
  `test_basics_64`（rc=1），保存后 213 份；ctest 570 → **579**。

## 演进记录

| 日期 | 变更 |
|---|---|
| 2026-12-17 | 首批落地：`lookupVisibleType` 内核改 canonical（显式声明语境）+ `declareInPath` / `registerClassScopeNames` 补表 + 模板名换算；单测 `TypeNameScope.*` 9 例、集成 tmpl_88（rc=127）与负例 basics_64（rc=1）、突变 3/3；基线 211 → 213 份 |
