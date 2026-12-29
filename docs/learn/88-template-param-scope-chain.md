# 88. 模板形参可见性收进解析期作用域表：删除 Parser 的形参帧链

> 定位：纯重构 + 一条遮蔽语义收紧。Parser 原先自己维护一条 `TemplateParamFrame`
> 帧链回答"是哪一位形参"，而 `ParseScopeTable` 的 `TemplateParam` 层已经登记了
> 同名的种类位——两份栈在同一个位置进出，生命周期完全同步。本轮把形参节点指针
> 直接挂在作用域条目上，`TemplateParamFrame` 退场，模板形参的"存在"与"身份"
> 回到同一条链。

## §0 定位与能力清单

- 定位：模板形参的名字可见性与形参身份统一由解析期活作用域表回答。
- 能力清单：
  - 模板形参登记时写入种类位与 `TemplateParam*` 负载；
  - `lookupTemplateParam` 沿作用域链内→外首命中，与 `classify` 同遮蔽顺序；
  - 内层普通声明同名时遮蔽外层模板形参；
  - 删除 Parser 私有形参帧链（`TemplateParamFrame` / `m_currentFrame`）。

## §1 理论背景

- **[temp.param]**：模板形参是模板声明的作用域内名字；它随模板头声明，随模板体
  结束而消失。存活范围就是一层 `TemplateParam` 作用域。
- **[basic.scope.pdecl]/9**：形参名的作用域从其声明点（声明符之后）开始 ——
  默认实参里写自身之外的前序形参可见，自身尚不可见。本实现"解析默认实参之后
  再登记"的顺序正是照这条排的。
- **[basic.scope.scope]（遮蔽）**：内层声明的名字遮蔽外层同名声明；同一条规则对
  模板形参同样适用（名字查找沿作用域链内→外首命中即停）。
- **[temp.local]/1**：模板形参在其作用域内可被其他声明遮蔽（clang 对
  `template<class T> struct Box { int T; };` 报 `shadowing template parameter`，
  本仓暂不做这条诊断，见 Out of Scope）。
- **编译原理概念**：符号表的作用域链（scope chain）——名字解析的答案由"最内层
  命中"决定；同一个名字在不同层可以指向不同实体。两份平行的栈各自维护"哪层
  有什么"，一旦同步点漏一处就会出现"存在但查不到身份"的分裂。
- **clang 源码对照表**：

| clang 位置（文件:函数） | 本实现位置 | 简化了什么 |
|---|---|---|
| `clang/lib/Parse/ParseTemplate.cpp:ParseTemplateParameterList` / `TemplateScopes.Enter` | `Parser::parseTemplateDecl` / `parseClassDecl` 成员模板分支的 `openScope(ScopeKind::TemplateParam, ...)` | 不做 `TemplateParameterScope` 的 `LookupResult` 多级缓存；只保留一层作用域条目 |
| `clang/lib/Sema/SemaDecl.cpp:PushOnScopeChains` | `ParseScopeTable::declare(name, bits, param)` | 名字与形参节点同条写入；不做 redeclaration 合并检查 |
| `clang/lib/Sema/SemaLookup.cpp:LookupName`（Scope 链逐层） | `ParseScopeTable::lookupTemplateParam` | 只沿活作用域链；形参层不持久化，不参与限定名持久上下文 |
| `clang/lib/Sema/SemaTemplate.cpp:ActOnTypeParameter` | `parseTemplateParameterList` 的形参入表 + 登记 | 只区分 Type/NonType/Template 三种 kind，无约束/概念 |
| `clang/include/clang/AST/TemplateBase.h:TemplateParameterList` | `TemplateDecl::templateParams` + 裸指针存入 `NameInfo::param` | 无 `TemplateParmPosition`（层深/位置编号）；对象由 shared_ptr 拥有、指针稳定 |

## §2 设计决策

1. **唯一事实源**：`NameInfo` 增加 `const TemplateParam* param = nullptr`；
   `declare(name, bits, param = nullptr)` 在登记种类位的同时写入形参负载。
   模板形参的"它是什么"（`classify`）与"是哪一位"（`lookupTemplateParam`）走同一条
   `m_stack`，不再有第二条 `m_currentFrame` 链。
2. **首命中即停**：`lookupTemplateParam` 沿链内→外，命中条目即返回其 `param`
   （普通声明命中返回空，不再外溯）；与 `classify` 的遮蔽顺序逐条一致。
3. **指针而不拷贝**：形参对象由 `TemplateDecl::templateParams` 的 `shared_ptr` 拥有，
   解析期间地址稳定；表里只存裸指针，离开形参层即随层销毁（形参层本就不持久化，
   不会泄漏到 `m_contexts`）。
4. **两阶段落地、分两次验证**：先做行为等价的迁移（跳过不带负载的条目 ⇒ 与旧帧链
   "看不见普通声明"一致），确认全量 ctest 与 226 份集成日志逐字节零漂移；再单独把
   遮蔽收紧为首命中，并加单测钉住。（两阶段最终只保留后者。）

```text
template<class T> struct Box { T v; };
          │
          ├─ parseTemplateDecl
          │    openScope(TemplateParam)          栈：[Global, TemplateParam]
          │    parseTemplateParameterList
          │        TemplateParam tp {T, Type}
          │        declare("T", Type, &tp)       └─ NameInfo{T: {Type, param=&tp}}
          │    parseClassDecl
          │        openScope(Class, "Box")       栈：[Global, TemplateParam, Class(Box)]
          │        parseType("T")
          │            lookupTemplateParam("T")
          │              沿链内→外：Class(Box) 无 T 条目
          │                        TemplateParam 命中 ⇒ &tp ✓
          │    closeScope()  ⇒ TemplateParam 层弹出，T 不再可见
```

## §3 可复现实验

```bash
# 单测：模板形参负载的登记 / 遮蔽 / 种类同位
./build-linux/unit_tests --gtest_filter='ParseScopeTemplateParam.*'

# 突变：登记丢指针 / 链方向反 / 遮蔽判据退场 三种都必须让单测变红
python3 tools/verify-template-param-scope-mutations.py

# 全量回归与日志基线
ctest --test-dir build-linux -j6
./logdiff.sh diff
```

## §4 观测点与验证结果

- 单测新增 4 例（`tests/unit/test_parse_scope.cpp`）：
  - `DeclaredParamIsFoundInItsScopeLayer`：登记后返回同一形参节点；离开层后为空；
  - `InnerParamShadowsOuterAndReturns`：内层形参遮蔽外层，出栈外层回来；
  - `ParamKindsShareOneChain`：类型 / NTTP / 模板模板三种形参同链、各自返回；
  - `OrdinaryDeclarationShadowsOuterParam`：内层普通声明遮蔽外层形参。
- 突变 3/3 单测侧全红（`tools/verify-template-param-scope-mutations.py`）。
- 全量 ctest 631 → **638/638** 全绿；集成 226 份**逐字节零漂移**（本轮没有新增
  集成用例：阶段二收紧的遮蔽形态此前无集成覆盖，观测点落在表单测层）。

## §5 边界（Out of Scope）

- `template<class T> struct Box { int T; };` 的 `shadowing template parameter` 诊断未做；
- 形参的层深/位置身份（用于 `[temp.local]/1` 拒收与 B87 的内外层同名遮蔽判据）未建；
- 依赖限定名里嵌套模板成员实参的替换缺口（`Box<T>::Inner<U>`）不在本轮；
- 模板形参层不参与限定名持久上下文（`T::x` 的查找仍由替换引擎负责）。

## §6 真实版多做了什么、为什么

- **clang 用 `TemplateParamScope` + `TemplateParmPosition` 记录形参的层级与位置**：
  它不仅能回答"是哪一位形参"，还能回答"属于第几层模板"，从而对
  `template<class T> template<class T>` 这类同名遮蔽给出准确诊断。本仓只差"哪一位"
  这一半，故先把节点指针挂进作用域条目；层深/位置身份留给后续 `[temp.local]/1` 诊断。
- **clang 的 `LookupResult` 区分声明种类并逐层记录可见性**：本仓 `NameInfo`
  只有位掩码 + 单个形参指针，够当前"种类 + 身份"两问；`lookupTemplateParam` 与
  `classify` 共用 `m_stack`，遮蔽顺序由同一段反向遍历保证。
- **clang 在模板定义时就检查形参被遮蔽（`shadowing template parameter`）**：
  本仓模板以蓝图形式延迟，解析期不报，属于已有边界，本轮不扩展。

## §7 演进记录

| 批次 | 内容 | 产物 |
|---|---|---|
| learn/88（本轮） | 形参负载进作用域表、删除 `TemplateParamFrame` 链、首命中遮蔽收紧 | 单测 4 例 + 突变脚本 3/3 + ctest 638/638 + 集成零漂移 |
