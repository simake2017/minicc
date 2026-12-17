# 79. 对象类型归一改循环：`normalizeObjectType()` 一份判据

> 定位：上一批（learn/78）把对象归一补到"剥 ptr + 剥 ref + 剥 const"三步，
> 但三步是**固定顺序的单趟**；`const C* const p; p->v` 是 `Const(Pointer(Const(C)))`，
> 外层 const 让"箭头解指针"那步落空，剥出指针后没人回头解引用。
> 同时 `inferCall` 与 `inferMember` 还各有一份归一 —— 本批收口成一份循环版。
> 读者：成员访问 / 成员调用、类型树归一、const 与引用表示（learn/23）的实现者。
> 审法：先看 `const C* const` 的层叠结构，再看为什么单趟不行、循环为什么还要
> 一个 `derefPointer` 一次性开关，最后看两条突变的观测方向正好相反。
> 语义 oracle 为本机 clang++-18 -std=c++20。

## §0 定位与能力清单

| 写法 | 类型树 | clang | 修前 minicc | 修后 minicc |
|---|---|---|---|---|
| `const C* const p; p->v` | `Const(Pointer(Const(C)))` | 合法 | ❌ `non-class type 'const C*'` | **`[member] C.v → int`** |
| `C* const p; p->v` | `Const(Pointer(C))` | 合法 | ❌ `non-class type 'C*'` | **`[member] C.v → int`** |
| `const C* p; p->v` | `Pointer(Const(C))` | 合法 | 合法（单趟恰好够） | **合法（不变）** |
| `const C& r; r.v` | `LRef(Const(C))` | 合法 | 合法 | **合法（不变）** |
| `const C* const p; p->get()` | `Const(Pointer(Const(C)))` | 合法 | ❌ 同上（走 `inferCall`） | **`[class-scoped member call]`** |
| `C** pp; pp->v` | `Pointer(Pointer(C))` | ill-formed | ❌ `non-class type 'C*'` | **仍拒收（不变）** |

## §1 理论背景

- **[expr.ref]**：`E1.E2` / `E1->E2` 里 `E1` 的类型要先归一 —— `->` 对指针
  **解一层**指针，引用与 cv 限定只是包装、不改变"这是哪个类"。剩下的不是类类型
  ⇒ ill-formed。
- **[expr.type]/1**：clang 里表达式类型**从不带引用**；const 在 `QualType`
  里随 `getUnqualifiedType()` 一类操作一起处理。clang 的成员访问入口没有显式
  "剥壳"这一步。
- **本仓的差异（learn/23 定的表示法）**：`Type` 是**语法骨架**，引用和 const
  都是树上的节点：`const C&` = `Reference(Const(C))`（const 在引用里面）、
  `C* const` = `Const(Pointer(C))`（const 在指针外面）、`const C* const` =
  `Const(Pointer(Const(C)))`。归一的每一步都只是剥掉一层壳，但壳的**层序不固定**：

  ```
  Const(Pointer(Const(C)))       ← const C* const p   （p 本身 const，指向 const C）
  Const(Pointer(C))              ← C* const p
  Pointer(Const(C))              ← const C* p
  LRef(Const(C))                 ← const C& r
  ```

- **编译原理对应物**：这是"按层剥类型构造子"的循环归一 —— 像剥洋葱而不是套模板
  匹配。clang 的 `QualType` 把 cv 做成位标志、引用不在表达式类型里，所以它的
  同款逻辑退化成几步查表；本仓把壳显式放在树上，就必须承认壳的层序可以任意交错。

## §2 设计决策

### 2.1 收口成 `normalizeObjectType()`（B88 §7 的遗留）

`inferMember` 与 `inferCall` 原来各有一份三步归一（`inferMember` 是 const 类对象
那批留下的，`inferCall` 是 learn/78 补的）。两份一模一样的判据各写一遍，正是
B73/B75 反复踩到的"同一判据两份实现只有一份对"—— 本批合成静态成员函数

```cpp
static TypePtr normalizeObjectType(TypePtr type, bool derefPointer);
```

两个入口只差一处参数：`inferMember` 传 `expr.isArrow`，`inferCall` 恒传 `true`
（调用入口对指针一律解一层，与旧行为一致）。

### 2.2 循环，而不是固定顺序的单趟

单趟的固定顺序（箭头 → 引用 → const）在 `Const(Pointer(Const(C)))` 上断成两步：

```
第①步 箭头解指针：外层是 Const，isPointer() 为假 ⇒ 不动
第②步 剥引用：不是引用 ⇒ 不动
第③步 剥 const：得到 Pointer(Const(C)) —— 指针露出来了，但解引用那步已经过去
结果： Pointer(Const(C)) 不是类 ⇒ non-class type 'const C*'
```

改成循环后，"当前最外层是什么就先剥什么"，直到剥不动为止：

```cpp
TypePtr t = type;
while (t) {
    if (t->isReference())                    t = t->referencedType;
    else if (t->isConst())                   t = t->stripConst();
    else if (derefPointer && t->isPointer()) { t = t->pointeeType; derefPointer = false; }
    else break;
}
return t;
```

**顺序变了但结果不变**：剥引用与剥 const 都是保序剥壳，谁先谁后都到同一个类名；
指针只在 `derefPointer` 为真时解一层。

### 2.3 `derefPointer` 用完即置假：指针只解一层

`C** pp; pp->v` 的 `->` 只解一层指针，解出来是 `C*`，不是类 ⇒ ill-formed。
若循环忘了把 `derefPointer` 置假，会在下一轮继续解引用到 `C`，**静默把非法程序放行**
（突变 `deref-flag-kept` 抓的就是这一条）。置假之后循环还剩剥引用/剥 const 的能力 ——
这是给 `C* const` 这类"指针外面还裹着 const"留的回头路。

### 2.4 两条突变的观测方向相反

| 突变 | 性质 | 观测模式 | 观测点 |
|---|---|---|---|
| 循环改回单趟固定顺序 | 合法程序被拒 | `has-not`（诊断出现） | tmpl_87 编不过，出现 `Cannot access member 'v' on non-class type` |
| `derefPointer = false;` 去掉 | 非法程序被放行 | `has`（诊断消失） | `test_basics_63` 的 `on non-class type 'C*'` 消失，rc 1 → 0 |

两条都在单测侧同时红（`MemberObjectNormalize.*`），两侧证据独立。
★ 与前两批一样：**构建失败不算行为证据**；m1 的观测点是诊断文案而非 rc
（合法程序被拒时根本没有运行 rc）；m2 观测的是负例的诊断是否消失。

## §3 真实版多做了什么、为什么

| 本实现 | clang 的做法 | 简化/差异 |
|---|---|---|
| 显式循环剥 `Reference` / `Const` / 一层 `Pointer` | 表达式类型从不带引用（[expr.type]/1），const 随 `QualType` 的规范类型处理 | 本仓 `Type` 是语法骨架、保留引用与 const 节点，归一无法省 |
| `derefPointer` 一次性开关 | `E1->getType()->getAs<T>` 里 `->` 隐含解引用（`PointeeType`），解出的仍是指针就不再解 | 同一语义；clang 没有"循环"形态，因为壳只有一层 cv |
| 两个入口共用 `normalizeObjectType()` | 两处都走 `LookupMemberExpr` 一条路径 | 本仓 `inferMember` 与 `inferCall` 是两个入口，只能靠共享函数收口 |

## §4 clang 源码对照表

| clang 文件:行:函数 | 本实现位置 | 简化了什么 |
|---|---|---|
| `clang/lib/Sema/SemaExprMember.cpp:681 LookupMemberExpr`（按 `E1` 的表达式类型分派，箭头取 `PointeeType`） | `semantic_analyzer.cpp:normalizeObjectType`（被 `inferMember` / `inferCall` 调用） | clang 的 `E1` 类型是 `QualType`：无引用、const 是位标志，剥壳是一步；本仓要循环剥树节点 |
| `clang/lib/Sema/SemaExprMember.cpp:657 LookupMemberExprInRecord` | `inferMember` 的类作用域查找 | clang 拿到已归一的记录类型直接查 `DeclContext` |
| `clang/lib/AST/Type.h`（`getPointeeType` / `getUnqualifiedType`） | `Type::stripConst` / `Type::referencedType` / `Type::pointeeType` | 本仓这些访问器直接暴露树节点，没有规范类型折叠 |

## §5 可复现实验命令

```bash
# 正例（返回值编码期望，rc 应为 63）
./build-linux/minicc tests/tmpl/test_tmpl_87_member_object_normalize.cpp -o /tmp/t87 && /tmp/t87; echo $?
clang++-18 -std=c++20 tests/tmpl/test_tmpl_87_member_object_normalize.cpp -o /tmp/t87c && /tmp/t87c; echo $?

# 负例（rc 应为 1，诊断含 non-class type 'C*'）
./build-linux/minicc tests/lang/test_basics_63_member_object_double_pointer_error.cpp -o /tmp/t63

# 单测
./build-linux/unit_tests --gtest_filter='MemberObjectNormalize.*'

# 突变验证（2/2 两侧必红）
python3 tools/verify-object-normalize-mutations.py
```

关键日志形状（tmpl_87，修后）：

```
[member] C.v → int    (offset=0, size=4)              ← f1..f4 四次字段访问
[member] C.get() → int    (method)                    ← callee 推导
[call] C.get(0 args) → int    [class-scoped member call]  ← g1/g2 成员调用主路
```

## §6 关键过程 ASCII 图

`const C* const p` 的剥壳过程（循环三圈）：

```
初值  Const(Pointer(Const(C)))
      │ isReference? 否   isConst? 是   ⇒ 剥 const
      ▼
      Pointer(Const(C))
      │ isConst? 否   derefPointer && isPointer? 是   ⇒ 解一层指针，derefPointer := false
      ▼
      Const(C)
      │ isConst? 是   ⇒ 剥 const
      ▼
      C            （isClass ✓ ⇒ 查成员 v）
```

单趟版本断在哪里：

```
初值  Const(Pointer(Const(C)))
      │ 第①步 箭头解指针：isPointer() 否（外层是 Const）⇒ 跳过
      │ 第②步 剥引用：否
      │ 第③步 剥 const ⇒ Pointer(Const(C))   ← 指针露出来，但解引用那步已过
      ▼
      Pointer(Const(C))  ⇒ 非类 ⇒ "Cannot access member 'v' on non-class type 'const C*'"
```

## §7 边界与观测点

- **指针只解一层**：`C** pp; pp->v` 仍在 `C*` 处停住并报错 —— 这是正确行为
  （负例 `test_basics_63` 钉住），不是缺口。
- **`const C* const p = &c;` 初始化仍拒收**：变量声明处缺资格转换
  （`C* → const C*`，实测 `Type mismatch in 'p': declared 'const C* const', got 'C*'`）；
  但作为函数实参传 `&c` 给 `const C* const` 形参可以（tmpl_87 正是这么调的）。
  这是初始化/实参两条赋值检查路径的差异，另立一批。
- **B64（ROADMAP §0.1 批 0-10）仍在**：`makeConst` 不归一"别名到引用"
  （`typedef C& CR; const CR` 产出 `Const(Reference)`），与归一循环无关 ——
  `Const(LRef(C))` 倒是循环能剥的，问题是它在语法层就存成了另一种形状。
- **不检查 const 写权限**：[class.mfct.non-static] 里 const 对象不能调非 const
  方法的检查未做；归一只管"这是哪个类"，不管"能不能写"。
- **零漂移的账**：既有 209 份集成基线**逐字节零变化**（本批只改了两个入口的
  归一实现，对原本能过的形态结果相同）；新增 tmpl_87（rc=63）与
  `test_basics_63`（rc=1）两份基线，保存后 211 份。
- **单测观测点**：`MemberObjectNormalize.*` 4 例 —— 前两例钉住循环的必要性，
  第三例是 `const C&` 回归，第四例钉住 `C**` 边界。

## 演进记录

| 日期 | 变更 |
|---|---|
| 2026-12-16 | 首批落地：`normalizeObjectType()` 循环版收口 `inferMember` / `inferCall`；单测 4 例、集成 tmpl_87（rc=63）与负例 basics_63（rc=1）、突变 2/2；基线刷新至 211 份 |
