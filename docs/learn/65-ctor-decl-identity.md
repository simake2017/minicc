# 65. 构造函数的身份由「节点类型」承载，不按名字认

> 定位：一个 declare 到底是构造函数还是普通方法 —— 这条判定在本项目里
> **从来不是按名字做的**，而是按节点类型做的（`ConstructorDecl` vs `FunctionDecl`）。
> 但 Sema 的「有无显式构造」判据里曾留着一句 `name == ownName` 兜底，
> 一直在暗示"名字也能认"。本批把这句兜底连根铲掉，并把"非法形态该由谁拦"
> 挪回它该在的位置（parser，[class.ctor]/1）。
> 标准：[class.ctor]/1（构造函数没有返回类型、名字是注入类名）、[class.copy.ctor]/1。
> 关联：[嵌套类的构造身份](62-nested-class-ctor-identity.md)、
> [六个特殊成员](63-special-members.md)、[访问控制](64-access-control.md)、BUGS.md B69。

## §0 定位与能力清单

| 形态 | 修前 | 修后 |
|---|---|---|
| `struct T { int T(); };` | rc=1，但错误是 **`[LINK ERROR]` 链接期 `T::T` 未定义** | rc=1，`[Parse Error] 1:16 at 'T': constructor cannot have a return type`（clang 同位置同文案） |
| `struct A { A clone(); };`（名字不撞类名） | 通过 | **不变**（通过） |
| `struct A { A(); };`（合法构造） | 通过 | **不变**（通过，走 `parseConstructorDecl`，不经过新判据） |
| Sema 的「有无显式构造」判据 | `kind == Constructor \|\| name == ownName` | **只看 `kind`** |
| 七个构造/析造点（parser 2 / 合成 3 / 克隆 2） | 类型都对 | **不变**（`kind` 由 `ConstructorDecl()` 的构造函数自动设） |

## 1 理论背景

**① `kind` 不是"谁设的变量"，是"节点的类型标签"。**

```cpp
// include/ast.h:707
struct ConstructorDecl : FunctionDecl {
    ConstructorDecl() { kind = NodeKind::Constructor; }
};
```

造 `make_shared<ConstructorDecl>()` 的那一刻，`kind` 就对了 —— parser 不需要、
也不应该再手写一遍。全仓七处造点全部按类型造：

| 造点 | 造什么 | 用于 |
|---|---|---|
| `parser.cpp:1346` | `ConstructorDecl` | 用户写的构造函数 |
| `parser.cpp:1370` | `DestructorDecl` | 用户写的析构函数 |
| `semantic_analyzer.cpp:1837` | `ConstructorDecl` | 合成的拷贝构造 / 移动构造 |
| `semantic_analyzer.cpp:2230` | `ConstructorDecl` | 合成的默认构造 |
| `semantic_analyzer.cpp:2240` | `DestructorDecl` | 合成的默认析构 |
| `template_instantiation.cpp:971` | `ConstructorDecl` | 实例化克隆的构造 |
| `template_instantiation.cpp:988` | `DestructorDecl` | 实例化克隆的析构 |

**② 那"名字"这条口径是什么？** `ConstructorDecl::name` 存的是**裸名**（注入类名，
`A`），而 `ClassDecl::name` 存的是**登记名**（`Outer::Inner`、`Box_int`）。
所以 `name == ownName` 这种比较天然只在"裸名对裸名"时成立 —— 它看着像判据，
实际上是在**猜**节点类型（`unqualifiedName` 才是那个换算的口径，learn/62）。

**③ 名字撞类裸名、又不是构造，在 C++ 里只有一种可能：非法程序。**
[class.ctor]/1 说"构造函数没有返回类型"；反过来说，一个**带返回类型**、名字又是
注入类名的 declare，既不是合法构造、也不是合法方法 —— clang 的
`Sema::ActOnFunctionDeclarator` 直接报 `constructor cannot have a return type`。

## 2 病灶：判据放错了层

```text
修前：
  parser ── 看见 "int T(" 有返回类型 ⇒ 当方法，造 FunctionDecl（不报错）
     │
     ▼
  sema   ── 「有显式构造吗」判据：kind==Constructor || name==ownName
     │      ⇒ name 撞上了 ⇒ 判成"已有构造" ⇒ 不合成默认构造
     ▼
  codegen ── 发 T::T(...) 调用
     ▼
  link   ── 找不到 T::T 定义 ⇒ [LINK ERROR]     ← 诊断在这里才现形
```

诊断落在**链接期**，而且文案是"符号未定义"—— 完全看不出是构造函数写错了。

★ 这条形态是被「核对我上一批写的注释」撞出来的：`semantic_analyzer.cpp:2221`
那行 `|| method->name == ownName` 当时被我写成"kind 判据的兜底"。
用户问了一句「parser 的时候并没有设置这个 kind 是构造吧？」——
顺着查清 `kind` 由节点类型定，再往下测"那名字兜底是不是死的"：

| 判据 | ctest / logdiff | `struct T { int T(); };` |
|---|---|---|
| `kind + name`（修前） | 全绿 / 零漂移 | rc=1（**链接期**失败） |
| 只留 `kind` | 全绿 / 零漂移 | **rc=0 静默通过** |

两边都是"全绿零漂移"，但非法形态的行为**相反** —— 说明名字兜底不是"多余"，
而是**唯一在拦它的东西**，只是拦得难看。真正的修法不是留着它，而是把判据
搬到能看见"返回类型"的那一层。

## 3 设计决策

### 3.1 判据落在 parser，因为只有那里同时看得见两件事

`parseFunctionDecl` 是唯一"既吃下了返回类型、又拿到了函数名"的位置：

```cpp
decl->returnType = parseType();                                    // ① 返回类型已吃下
const Token& nameToken = expect(TokenType::Identifier, "...");
decl->name = nameToken.text;
if (!ownerClass.empty() && decl->name == unqualifiedName(ownerClass)) {   // ② 名字 == 类裸名
    errorAt(nameToken, "constructor cannot have a return type");
}
```

- `!ownerClass.empty()` ⇒ 只在类作用域里判（自由函数没有注入类名）；
- `unqualifiedName(ownerClass)` ⇒ 登记名换算成裸名（learn/62 的口径，**唯一**换算点）；
- 合法构造 `A() {}` 在成员循环里走的是 `parseConstructorDecl`，到不了这里。

### 3.2 兜底随之删除：判据单点，不是判据叠层

parser 拦住之后，`semantic_analyzer.cpp` 的「有无显式构造」判据就只剩
`kind == NodeKind::Constructor` —— 这一次是**真的**可以删（有突变 m1 证明：
删掉 parser 检查而 Sema 又只认 kind，非法程序立刻变成 rc=0）。

★ 两次实测合起来才构成完整结论：

| 状态 | 合法程序 | 非法程序 `int T();` |
|---|---|---|
| Sema 只认 kind、parser 无检查 | 全绿零漂移 | **rc=0 静默通过**（不可接受） |
| Sema 只认 kind、**parser 有检查** | 全绿零漂移 | rc=1，干净的 Parse Error ✅ |

「能删」这件事不是靠推理，是靠"两条腿都装上了"验证的。

```text
        ┌──────────────────────────────┐
        │  parser: 带返回类型 + 名字撞类名 │──► Parse Error（[class.ctor]/1）
        └──────────────┬───────────────┘
                       ▼ 合法输入继续
        ┌──────────────────────────────┐
        │  sema: kind == Constructor ?   │──► 决定是否合成默认构造
        └──────────────────────────────┘
              （不再有 name == ownName）
```

## 4 clang 源码对照

| clang 位置 | 干什么 | 本实现位置 | 简化了什么 |
|---|---|---|---|
| `Sema::ActOnFunctionDeclarator`（SemaDecl.cpp） | 发现 DeclSpec 带构造函数说明符却又有返回类型 ⇒ 报错 | `parseFunctionDecl` 的 `constructor cannot have a return type` | clang 在 DeclSpec 阶段就标了 `setFunctionSpecConstructor`，本实现是名字对撞后再判 |
| `Parser::ParseDeclarationSpecifiers`（ParseDecl.cpp） | 名字解析时就认出注入类名 | `decl->name == unqualifiedName(ownerClass)` | 没有 `isInjectedClassName` 的完整判定（还要考虑 typedef/别名） |
| `Decl::getKind()` / `isCXXConstructor()`（DeclBase.h） | 声明种类由类决定，不按名字 | `ConstructorDecl` / `DestructorDecl` 的构造函数设 `kind` | 一致，本实现的 `kind` 就是"类型标签" |
| `SemaDeclCXX.cpp` 合成特殊成员处 | 判断"用户是否声明了拷贝构造"走 DeclKind + 形参形态 | `synthesizeSpecialMembers` 的 `kind == Constructor` + `specialKind` | 一致 |

## 5 可复现实验

```bash
cd /root/cppproject/mycompiler
cmake --build build-linux -j6

# ① 非法：构造函数带返回类型 ⇒ Parse Error，位置与文案同 clang
cat > /tmp/bad.cpp <<'EOF'
struct T { int T(); };
int main() { T t; return 0; }
EOF
./build-linux/minicc /tmp/bad.cpp        # [Parse Error] 1:16 at 'T': constructor cannot have a return type
clang++-18 -std=c++20 -c /tmp/bad.cpp -o /dev/null   # error: constructor cannot have a return type

# ② 合法：名字不撞类名 ⇒ 通过
cat > /tmp/good.cpp <<'EOF'
struct A { A clone(); int v; };
int main() { A a; return 0; }
EOF
./build-linux/minicc /tmp/good.cpp -o /tmp/good && /tmp/good; echo "rc=$?"   # rc=0

# ③ 单测
./build-linux/unit_tests --gtest_filter='CtorDecl.*'      # 3 例全绿

# ④ 突变验证（2 条判据，单测 + 集成两侧）
./tools/verify-ctor-decl-mutations.sh
```

## 6 边界（如实登记）

1. **只认"名字 == 类裸名"这一种写法**：`typedef` / `using` 给类起的别名当构造函数名
   也是非法的（`using X = T; struct T { int X(); };`），本实现不拦 —— clang 会拦。
2. **报错位置是函数名 token**（`1:16` 落在 `T` 上），clang 的位置也落在名字上，
   但 clang 还会补 `note` 指向类声明 —— 本项目只有一条 error。
3. **构造函数不能是 `static` / 不能是 `virtual`** 等 [class.ctor] 的其余约束仍未检查，
   与本批同源，留给后续。
4. 本批**不涉及** B68（合成的默认构造不调基类构造），那是另一个缺口。

## 7 测试与突变验证

- 单测 `tests/unit/test_ctor_return_type.cpp`（`CtorDecl.*` **3 例**）：
  ① 带返回类型的构造 ⇒ 拒收，文案断言；
  ② 名字不像类名的方法 ⇒ 不误伤；
  ③ ★ 合成判据只看 kind —— `struct S { int v; };` 照样合成一个默认构造与一个析构，
  且不存在"普通 `FunctionDecl` 却叫类名"的成员（数默认构造而非全部构造：
  拷贝/移动构造也是 `ConstructorDecl`，构造节点总数是 3）。
- 集成负例 `tests/lang/test_basics_45_ctor_return_type_error.cpp`（rc=1，双 clang 对拍）。
- 突变验证 `tools/verify-ctor-decl-mutations.sh`：**2 条突变**
  （m1 删掉 parser 检查 / m2 判据恒真），单测侧与集成侧**两侧全红**。
  ★ 集成侧的判据不能只看 rc：m1 下负例 rc 仍是 1（变成了链接期失败），
  必须同时断言诊断里含 `[Parse Error]` 与那句文案。

## 8 真实版多做了什么、为什么

- **注入类名的完整判定**：clang 在 `Parser::ParseDeclarationSpecifiers` 里认
  `isInjectedClassName`，还要处理类模板里的 `A<T>` 写法（`A<T>::A` 才是构造）；
  本实现是"名字字符串相等"，对模板实例里的构造依赖 `parseConstructorDecl` 那条路。
- **诊断质量**：clang 会给出 `note: 'T' declared here` 与更精确的返回类型位置。
- **其余 [class.ctor] 约束**：不能有返回类型只是一条，还有"不能是 static / 不能
  cv 限定 / 不能是模板"等一整套，clang 集中在 `Sema::CheckConstructor`。

## 9 演进记录

- 2026-11-29：本批落地（BUGS.md B69，承接 B67 访问控制批的核对工作）。
  起点是用户指着 `semantic_analyzer.cpp:2221` 问「parser 的时候并没有设置这个 kind
  是构造吧？」—— 核实结论是"kind 由节点类型设，七处造点全对"，
  再往下问"那名字兜底是不是死的"，两条实测（合法程序零漂移 / 非法程序 rc 从 1 变 0）
  合起来才说明它**不是多余的死分支，而是唯一在拦非法形态的东西**。
  ⇒ 修法不是"删掉兜底"，而是"把判据搬到能看见返回类型的那一层"，
  兜底随之自然退场。**先测非法形态，再决定合法路径上的死分支能不能删。**
