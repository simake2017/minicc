# 73. 虚表的段集合：一张 _ZTV 是一组表，不是一张表

> 定位：多继承虚表布局的三条 ABI 偏差（BUGS.md B80/B81/B82）一次收口。
> 读者：学习对象模型、虚派发与 Itanium ABI 的开发者。
> 审法：先看槽序是否与 clang 逐槽一致，再看运行派发，最后看尺寸越界。
> 名词版本：v1；语义 oracle 为本机 clang++-18，源码坐标来自本机 LLVM 工作树。

## §0 定位与能力清单

| 能力 | 修前实测 | 修后实测 |
|---|---|---|
| 覆写次基类虚函数后，经 `D*` 的虚派发 | 退化直接调用 `D::g`；`E : D` 时 rc=200（clang 231） | 派发到 `E::g`，rc=231，与 clang 一致 |
| `E : D` 继承次表段（`B*` 指向 `E`） | 无段可装 ⇒ 读到野 vptr，rc=139 | 段整段继承，rc=200，与 clang 一致 |
| `struct D : A, B {}` 的对象尺寸 | 8 字节（clang 16）⇒ 构造期越界写 | 16 字节，相邻 guard 不被冲 |
| 单继承、无次基类 | 无段、无 thunk | 不变（单测钉住） |
| 主表/次表槽序 | 主表少格、次表随直接基类 | 与 clang `_ZTV` 逐槽同序 |

## §1 理论背景

- Itanium C++ ABI §2.5.2（`clang/lib/AST/VTableBuilder.cpp:1478` 逐字引用）：
  一个类的虚函数**只要被声明就在主表占一格**，唯一例外是"覆写主基类的函数且返回类型
  转换无需调整"。⇒ 覆写**次基类**虚函数必须在主表新增一格。
- 同一节的 virtual table group：一张 `_ZTV` 是**一组**表段 —— 主表段 + 每个多态基类
  各一段。段属于**对象里的那个子对象**，与它是不是"直接基类"无关。
- 每段表头 16 字节：`offset-to-top`（本子对象到最派生对象的位移，取反）与
  `type_info` 指针。次表段里被覆写的槽放 non-virtual thunk：
  `this += offset-to-top; jmp 实现`。
- 编译原理对应物：虚表是"静态排好、运行期只读"的分派表；多继承把一张表拆成
  若干段，用同一个对象里的多根 `_vptr` 指向各段 —— 编译期确定槽序、运行期只做
  一次间接跳转，没有查表搜索。

## §2 设计决策

### 2.1 段的身份与基类子对象的身份分开

| 结构 | 回答的问题 | 原状态 |
|---|---|---|
| `BaseSubobject` | 对象里有哪个子对象、偏移多少（**对象布局**） | 还兼管次表槽位与段偏移 |
| `VTableSegment` | `_ZTV` 里有哪几段、每段什么槽（**虚表布局**） | 不存在 ⇒ 段只能挂直接基类 |

新增 `VTableSegment`：`baseClassName`、`ownerBaseName`（空 = 本类直接次基类，
否则段随该直接基类继承而来）、`offsetInOwner`、`offset`、`offsetToTop`、
`vtableSegmentOffset`、`entries`。`BaseSubobject` 退回到只描述对象布局
（`entries` 与 `vtableSegmentOffset` 两个字段删除）。

判据单点：**段的集合只由 Sema 的 `classLayout.vtableSegments` 给出**。
CodeGen 的虚表发射与五处 `_vptr` 安装全部读它，不再从 `bases` 反推。

### 2.2 主表新增槽的判据只留一条

`if (!overriddenInPrimary)` —— 照 ABI 原文，例外只覆盖主基类。覆写次基类时：

- 主表：新增一格，直接填本类实现（`thunkAdjust = 0`）；
- 次表段：那一格改指本类实现并标 `isOverridden`（发射时变成 thunk）。

`isOverridden` 在两边语义一致（"这一格不再指向基类实现"），区别只在有没有
this 调整：主表槽偏移为 0，不需要跳板。

### 2.3 偏移与 thunk 调整量只有一个计算点

放在 `injectVTableAndRTTI` 而不是 `[relocate]`：段里的覆写标记是**方法循环**写的，
而 `[relocate]` 跑在方法循环之前。位置晚一步，但一个量仍只算一次：

```text
直接次基类：seg.offset = sub.offset，seg.offsetToTop = sub.offsetToTop（抄，不重算）
继承来的段：seg.offset = ownerSub.offset + seg.offsetInOwner
覆写槽    ：entry.thunkAdjust = seg.offsetToTop
```

这与 learn/70 的教训同源：调整量只能是**一个**数，谁都不许在发射点另算一遍。
vtable 侧的权威由此从 `BaseSubobject::offsetToTop` 移到 `VTableSegment::offsetToTop`，
直接次基类那份仍是**抄**来的同一个值，不是第二次计算。

### 2.4 对象尺寸不留捷径

`computeClassLayout` 末尾原有 `if (decl->fields.empty() && hasVTable) totalSize = 8`，
只对"自己一根 _vptr"成立。`currentFieldOffset` 本来就按"所有子对象尾部"累加，
无字段时它就是正确尺寸 ⇒ 删除该分支（BUGS.md B82）。

### 2.5 测试怎么让三种错误都显形

| 错误 | 只用退出码看得出来吗 | 本批的观测点 |
|---|---|---|
| 主表缺格 | 不能：静态类型恰为 `D` 时直接调用结果相同 | 再派生一层 `E : D` 并覆写 |
| 段不继承 | 能，但形态是 SIGSEGV | 单独用例 + 单测断言段的 owner/offset |
| 尺寸少 8 字节 | 不能：写进数据段空白，读回仍正确 | 相邻 guard 变量 + 单测断言 `totalSize` |

槽序一致性的正面证据：`_ZTV1E` 与 clang 逐槽相同
（`0 / _ZTI1E / A::f / E::h / -8 / _ZTI1E / thunk`）。

## §3 真实版多做了什么、为什么

- clang 用 `ItaniumVTableBuilder` 递归：`AddMethods`（含主基类槽合并）→
  `LayoutSecondaryVTables` 为每个多态基类建段，段所属是 `BaseSubobject`，
  与"是否直接基类"无关；本仓补的就是这一步的**传递性**。
- clang 的槽位身份是 `GlobalDecl` 句柄 + `ReturnAdjustment`；本仓是
  "裸名 + 形参类型链 + `isOverridden`/`thunkAdjust`"，足够表达非虚继承的情形。
- clang 还处理协变返回的 `this`/返回双调整、虚继承的 vbase 偏移、
  construction vtable（构造期间就按本层虚表派发）、`-fno-rtti` 布局裁剪 ——
  本批一项都没做（见 §7）。
- clang 的 `ItaniumRecordLayoutBuilder::LayoutNonVirtualBases` 同样以"已占用右端"
  累加子对象；本仓 `computeClassLayout` 的 `currentFieldOffset` 是同一形态。

## §4 clang 源码对照表

| clang 源码位置 | 本实现位置与简化 |
|---|---|
| `clang/lib/AST/VTableBuilder.cpp:1337:ItaniumVTableBuilder::AddMethod`（主表占槽判据，:1478 引 ABI 原文） | `src/sema/semantic_analyzer.cpp` 方法循环里的 `if (!overriddenInPrimary)` |
| `clang/lib/AST/VTableBuilder.cpp:1467:AddMethods`（基类槽位合并、覆写原地改写） | 继承循环里 `vtableEntries` 拷贝 + 方法循环的主表扫描 |
| `clang/lib/AST/VTableBuilder.cpp:975:LayoutSecondaryVTables`（每个多态基类建一段） | 继承循环里构造 `VTableSegment` 并整段继承 |
| `clang/lib/AST/RecordLayoutBuilder.cpp:1017:LayoutNonVirtualBases` | `computeClassLayout` 的 `currentFieldOffset` 累加 |

以上锚点只用 rg 核实函数定义位置，不移植上游代码。

## §5 可复现实验命令

```bash
cmake -S . -B build-linux -DCMAKE_CXX_COMPILER_LAUNCHER=ccache -DCMAKE_C_COMPILER_LAUNCHER=ccache
cmake --build build-linux -j6 --target minicc unit_tests
./build-linux/unit_tests --gtest_filter='VTableSegments.*'
ctest --test-dir build-linux -j6
python3 tools/verify-vtable-segment-mutations.py

# 逐槽对照（B80/B81 的形态）
clang++-18 -std=c++20 -S tests/mi/test_mi_15_inherited_secondary_segment.cpp -o /tmp/c.s
./build-linux/minicc tests/mi/test_mi_15_inherited_secondary_segment.cpp -S -o /tmp/m.s
```

| 验证 | 结果 |
|---|---|
| 新增单测 | `VTableSegments.*`：6/6 |
| 全量 ctest | 530/530，含模板 01..10 红线 |
| clang / minicc 运行对拍 | mi_14：231 / 231；mi_15：200 / 200；mi_16：2 / 2 |
| 主表占槽突变 | 单测红；mi_14 运行 200（不是 231） |
| 段继承突变 | 单测红；mi_15 SIGSEGV（Python 返回码 -11） |
| 对象尺寸突变 | 单测红；mi_16 运行 101（guard 被冲） |
| 既有集成日志 | 8 份有意漂移（新增主表槽 / 新日志措辞 / 新段），其余逐字节不变 |

## §6 关键过程 ASCII 图

```text
struct A { virtual f; };  struct B { virtual g; };  struct D : A, B { g 覆写 };  struct E : D { h 覆写 g };

对象 D:  [ _vptr(A/D 主表) ][ _vptr(B 段) ][ D 的字段 ]
           |                     |
           |                     +--> _ZTV1D + 段偏移: [ott=-8][_ZTI1D][thunk -> D::g]
           +------------------------> _ZTV1D 主表: [0][_ZTI1D][A::f][D::g]   ← B80 补的那格

对象 E:  [ _vptr(E 主表) ][ _vptr(B 段，随 D 继承) ][ E 的字段 ]
                             |
                             +--> _ZTV1E 次段: [ott=-8][_ZTI1E][thunk -> E::g]

段集合 = 主表段 + （直接次基类各一段）+ （基类 _ZTV 里继承来的段）
```

## §7 边界与观测点

- 虚继承的 vbase 偏移、构造期 construction vtable 未做。
- 协变返回的返回调整（与 B65 同族）未做：槽里仍只放函数地址或 thunk。
- 菱形继承（`E : D, A` 这类）未做专门用例：同一基类可能出现两个子对象，
  段与子对象一一对应的关系需要再想清楚（当前实现按名字找 owner，重名会取第一个）。
- 段的先后顺序取"直接基类声明顺序 + 继承段跟随 owner"，与 clang 对本仓用例逐槽一致；
  更复杂的继承图未逐槽比对。
- `dynamic_cast` 的基类表仍只用**直接**基类（`classLayout.bases`），这是对的；
  传递子对象不进 RTTI 表。
- 日志观测点：`[MI] secondary '<X>': offset N, ott M, K slots（覆写 Q 个走 thunk）`；
  汇编观测点：`_ZTV` 里主表槽数、次段表头与 thunk 标签。

## 演进记录

| 日期 | 版本 | 变化 |
|---|---|---|
| 2026-12-08 | v1 | B80/B81/B82：段模型独立 + 主表占槽判据 + 尺寸捷径删除；6 单测、3 集成、3 突变 |
