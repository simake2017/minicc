# 74. 对象布局与虚表组：一次定稿

> 定位：N4（TODO.md §N）—— 把「对象布局」与「虚表组」从三处接力收成一个落笔点，
> 顺便把两处硬编码 8 字节对齐与 thunk 的旧口径一起修掉。
> 读者：学习对象模型、对齐规则、虚派发与 Itanium ABI 的开发者。
> 审法：先看 `sizeof` / 偏移是否与 clang 相同，再看 `_ZTV` 槽序，最后看 thunk 的 this 调整。
> 语义 oracle 为本机 clang++-18，源码坐标来自本机 LLVM 工作树。

## §0 定位与能力清单

| 能力 | 修前实测 | 修后实测 |
|---|---|---|
| `struct X{int}; struct Y{int}; struct Z : X, Y {int z;}` 的字段偏移 | `0 / 8 / 16` | `0 / 4 / 8`，与 clang 一致 |
| 同一程序的 `sizeof(Z)` | 20 | **12**，与 clang 一致 |
| 类自身的对齐要求 | 不记录 | `ClassLayout::alignment`（Z = 4） |
| 主表表示 | 独立的 `ClassLayout::vtableEntries` + `VTableEntry::index` | **段集合的第 0 段**，槽带距地址点的字节偏移 |
| CodeGen 定位槽 | `entry.index * 8` | 直接用 `addressPointOffset` 作位移 |
| `E : Y, D`（D 覆写其自身次基类 A 的 f）经 `A*` 调用 | this 调到 Y 子对象，rc=**88**（clang 3） | this 调到 D 子对象，rc=**3**，与 clang 一致 |
| 段里 target 属于中间基类时 | 调整量 = 段偏移取反（错） | 调整量 = 目标子对象偏移 − 调用子对象偏移 |
| 布局自检 | 无 | vptr 写入范围 / 地址点 / 槽序三条例行断言 |

## §1 理论背景

- **[basic.align]**：每个子对象（基类子对象、字段）的起始偏移必须是它**自身**对齐的
  倍数；类自身的对齐 = 所有成员与基类对齐的递归最大值。基类的对齐不是"一律 8"——
  一个只含 `int` 的类对齐是 4。
- **Itanium C++ ABI §2.5.2（virtual table group）**：一张 `_ZTV` 是**一组段**，
  第 0 段是主表（offset-to-top 恒 0），其后每个多态基类各一段。主表与次表在 ABI 里
  是同一种东西 —— 这是本批把两套表示合并的依据。
- **Itanium C++ ABI §2.4（non-virtual thunk）**：thunk 是
  `this += 常量; jmp 目标`，常量的定义是
  「**目标方法需要的子对象地址 − 调用方传进来的子对象地址**」。
  非虚继承下两边都是编译期常量，所以 thunk 体里只有一次立即数加法。
- **编译原理对应物**：布局是"编译期算一次、运行期只读"的数据 —— 对象坐标
  （子对象偏移、vptr 写入偏移）与表坐标（段表头偏移、槽距地址点偏移）是两套坐标，
  一旦让其中一套去推算另一套，就会出现"改了一处忘了另一处"的静默漂移。

## §2 设计决策

### 2.1 段是虚表的唯一表示

`ClassLayout` 删掉 `vtableEntries`，`VTableEntry` 删掉 `index`；主表 = `vtableSegments[0]`
（`isPrimary = true`）。每个槽带 `addressPointOffset`（距地址点的字节偏移）与
`targetSubobjectOffset`（目标方法所属子对象在对象内的偏移）。

| 结构 | 回答的问题 |
|---|---|
| `BaseSubobject` | 对象里有哪个基类子对象、偏移多少（**对象布局**） |
| `VTableSegment` | `_ZTV` 里有哪几段、每段几槽、段头 ott 多少、vptr 写给谁（**虚表布局**） |
| `VTableEntry` | 这一槽在段里的字节偏移、目标方法、this 调整量（**槽**） |

```cpp
struct VTableSegment {
    bool        isPrimary;          // 第 0 段恒为 true
    std::string baseClassName;      // 段归属的类（主表 = 本类）
    std::string ownerBaseName;      // 空 = 直接次基类；否则段随该直接基类继承
    uint32_t    offsetInOwner;
    uint32_t    offset;             // 子对象偏移 == 对象内 vptr 写入偏移
    int         offsetToTop;
    uint32_t    vtableSegmentOffset;// 段表头在 _ZTV 内的偏移
    std::vector<VTableEntry> entries;
    uint32_t addressPoint() const { return vtableSegmentOffset + 16; }
};
```

判据单点：**段集合只由 Sema 的 `classLayout.vtableSegments` 给出**。
CodeGen 的虚表发射、五处 `_vptr` 安装、虚调用、虚析构槽查找全部读它。

### 2.2 一次定稿：`finalizeClassLayout`

原来一个类的布局是**三处接力**算出来的：

```text
processClassDecl 继承循环  → 合并字段、抄主表槽、造段、[relocate] 摆子对象（硬编码 8）
方法循环                   → 覆写裁定、主表追加（顺手记 index）
computeClassLayout         → 字段偏移 / 总大小（字段起点又硬编码 8）
injectVTableAndRTTI        → 段偏移、ott、thunk 调整量、_ZTV 内段偏移
```

现在收成一次调用，内部五步只为可读：

```text
finalizeClassLayout(decl, primaryEntries)
  ① placeBaseSubobjects  主基类占 0，其余按【基类自身对齐】摆放；顺带建祖先偏移表
  ② layoutFields         字段按自身对齐落位；算 totalSize / alignment
  ③ layoutVTableGroup    第 0 段 = 主表；填段偏移、槽偏移、thunk 调整量、_ZTV 内段偏移
  ④ verifyVTableGroup    vptr 写入范围 / 地址点 / 槽序一致性三条例行断言
```

`primaryEntries` 是**过渡容器**（方法循环里裁定完的主表槽），刻意不放进
`ClassLayout`：定稿之前它只是半成品，不该出现在"已定稿的布局"里。

### 2.3 thunk 调整量的通用式

```text
thunkAdjust = 目标方法所属子对象偏移 − 段所代表子对象的偏移
```

旧口径是「段偏移取反」，等价于假定目标就是本类。一旦目标属于**中间基类**就错：

| 情形 | 旧口径 | 正确值 |
|---|---|---|
| 本类覆写次基类函数（`D : A, B` 的 B 段） | `-16` | `-16`（恰好对） |
| 目标属于中间基类（`E : Y, D` 的 A 段装 `D::f`） | `-32` | **`-16`** |

目标子对象的定位沿**段所代表的子对象**走，而不是全局"先到先得"表：

1. 目标就是本类 ⇒ 偏移 0；
2. 目标在「段代表类」的祖先链上 ⇒ `段偏移 + 该类内部的相对偏移`；
3. 段是继承来的、目标却在 owner 侧（中间基类）⇒ 换成 owner 的坐标系再算一次。

第 2 条的顺序很重要：菱形下同一个基类有两个子对象（`Diamond : P, Q` 里 P 内的 X
与 Q 内的 X），Q 段的槽要的是 **Q 里那个 X**。若用全局表（先到先得）会答成 P 链上的
X（偏移 0），凭空多出一个 -16 的 thunk，this 落到错误子对象。单测
`ClassLayoutFinalize.DiamondSegmentUsesOwnSubobject` 钉住这一条。

### 2.4 两处硬编码 8 字节对齐退场

| 位置 | 旧 | 新 |
|---|---|---|
| 基类摆放 | `alignTo(place, 8)` | `alignTo(place, 基类自身 alignment)` |
| 自身字段起点 | `alignTo(基类区右端, 8)` | 直接从前一字段尾部、按本字段对齐继续 |

第二处直接删除：每个字段本来就 `alignTo(cursor, fieldAlign)`，多对齐一次 8 只会
凭空多出填充（Z 的 `z` 从 8 漂到 16）。

### 2.5 自检：让漂移在编译期响

`verifyVTableGroup` 在定稿末尾跑三条断言：

```text
① 段在 _ZTV 内首尾相接：seg.vtableSegmentOffset == 预期累加值
② vptr 写入范围：seg.offset + 8 <= totalSize（主表的 seg.offset 必须为 0）
③ 槽序一致性：第 i 槽的 addressPointOffset == i * 8
```

这三条以前全靠"写的时候恰好一致"。一旦漂移，编译、链接、rc 全照旧，只有运行值变 ——
learn/70 的病灶就是这个形状。做成硬断言后，违反就是编译期错误。

## §3 真实版多做了什么、为什么

- clang 的布局由 `ASTRecordLayout` 承载，**一次**建完（`RecordLayoutBuilder::BuildLayout`
  → `LayoutFields` → `LayoutNonVirtualBases` → `FinishLayout`），字段偏移与基类偏移
  出自同一遍累加。本仓原来是"基类一轮、字段一轮、虚表再一轮"，本批收口对齐到同一形态。
- clang 的基类对齐来自 `ASTRecordLayout::getAlignment()`，`LayoutBase` 直接用它，
  不存在"统一 8"这种写法。
- clang 的 thunk 常量由 `VTableBuilder` 记在 `ThisAdjustment` 里，
  `CodeGenFunction::EmitThunk`（CGVTables.cpp）按它发射
  `this += fixed; jmp`；虚继承的 vbase 偏移才需要运行期读 vtable。
- clang 的槽位身份是 `GlobalDecl` + 各种 `Adjustment`（this/return/vcall），
  本仓用"裸名 + 形参类型链 + thunkAdjust"表达非虚继承的情形。
- clang 有 `-fdump-record-layouts` 直接打印布局；本仓把布局打进日志
  （`Memory Layout of '<X>'` / `[vtable]` 段与槽），并新增 `alignment` 一行。

## §4 clang 源码对照表

| clang 源码位置 | 本实现位置与简化 |
|---|---|
| `clang/lib/AST/RecordLayoutBuilder.cpp:RecordLayoutBuilder::LayoutBase`（基类按自身对齐落位） | `SemanticAnalyzer::placeBaseSubobjects` |
| `clang/lib/AST/RecordLayoutBuilder.cpp:RecordLayoutBuilder::LayoutFields`（字段按自身对齐） | `SemanticAnalyzer::layoutFields` |
| `clang/lib/AST/RecordLayoutBuilder.cpp:RecordLayoutBuilder::FinishLayout`（尾部补齐到最大对齐） | `layoutFields` 末尾 `alignTo(cursor, maxAlign)` |
| `clang/lib/AST/ASTRecordLayout.h:getBaseClassOffset`（祖先偏移递归） | `ClassLayout::subobjectOffsets` + `findSubobjectOffset` |
| `clang/lib/AST/VTableBuilder.cpp:ItaniumVTableBuilder::LayoutPrimary`（主表也是段） | `layoutVTableGroup` 造第 0 段 |
| `clang/lib/AST/VTableBuilder.cpp:LayoutSecondaryVTables`（次段与槽序） | 继承循环造段 + `layoutVTableGroup` 填偏移 |
| `clang/lib/CodeGen/CGVTables.cpp:CodeGenFunction::EmitThunk`（立即数加法） | `CodeGen::emitThunk` |
| `clang/lib/CodeGen/CGVtable.cpp:CodeGenFunction::EmitVTablePtr`（地址点 + 槽偏移） | 五处 `_vptr` 安装读 `seg.addressPoint()` |

以上锚点只用 rg 核实函数定义位置，不移植上游代码。

## §5 可复现实验命令

```bash
cmake -S . -B build-linux -DCMAKE_CXX_COMPILER_LAUNCHER=ccache -DCMAKE_C_COMPILER_LAUNCHER=ccache
cmake --build build-linux -j6 --target minicc unit_tests
./build-linux/unit_tests --gtest_filter='ClassLayoutFinalize.*'
ctest --test-dir build-linux -j6
python3 tools/verify-layout-finalize-mutations.py

# 对齐对拍（布局产物）
clang++-18 -fdump-record-layouts -c tests/mi/test_mi_17_layout_alignment.cpp -o /dev/null 2>&1 | head -20
./build-linux/minicc tests/mi/test_mi_17_layout_alignment.cpp -o /tmp/z 2>&1 | grep -A6 "Memory Layout of 'Z'"

# thunk 对拍（逐槽）
clang++-18 -std=c++20 -S tests/mi/test_mi_18_thunk_intermediate_base.cpp -o /tmp/c.s
./build-linux/minicc tests/mi/test_mi_18_thunk_intermediate_base.cpp -S -o /tmp/m.s
```

| 验证 | 结果 |
|---|---|
| 新增单测 | `ClassLayoutFinalize.*`：9/9 |
| 全量 ctest | 539/539（含模板 01..10 红线） |
| 集成 `mi_17`（对齐 / 主基类声明在第二位 / 自有 vptr） | minicc 55 / clang 55 |
| 集成 `mi_18`（目标属于中间基类） | minicc 231 / clang 231 |
| `E : Y, D` 的 `_ZTV1E` 与 clang 逐槽 | 主表 `[0][_ZTI1E][Y::g]`、D 段 `[-16][_ZTI1E][B::h][D::f]`、A 段 `[-32][_ZTI1E][thunk -16]` —— 同序同值 |
| 突变 5/5 | 单测全红 + 集成观测全红（见下） |
| 既有 200 份集成基线 | **168 份日志漂移、33 份汇编漂移；rc 与运行输出 0 份变化** |

突变清单（`tools/verify-layout-finalize-mutations.py`）：

| 突变 | 单测 | 集成观测 |
|---|---|---|
| 基类摆放退回硬编码 8 | 红 | 布局产物里 `+4: Y.y` 消失（Y 漂到 +8） |
| 字段起点退回硬编码 8 | 红 | 布局产物里 `+8: z` 消失（z 漂到 +12） |
| CodeGen 槽偏移整体 +8 | 红 | 运行 SIGSEGV |
| thunk 退回「段偏移取反」 | 红 | 运行 SIGSEGV |
| 主表新槽改插到最前 | 红 | mi_14 运行 10（应为 231） |

★ 前两条**运行 rc 抓不到**：布局偏差与字段读取出自同一份布局，自洽 ⇒ 程序照跑、
值一模一样。所以「对齐」类突变的观测点只能放在**布局产物**（日志里的偏移行）。
这正是本批的核心教训：静默偏差要靠"与 clang 对拍布局"暴露，不能等运行值变。

## §6 关键过程 ASCII 图

```text
struct A{int a; virtual f;}  struct B{int b; virtual h;}  struct D : B, A { int d; f 覆写 }
struct Y{int y; virtual g;}  struct E : Y, D {}

对象 E（56 字节, align 8）:
  +0   [ _vptr(E 主表) ]      +8  [ Y.y ]
  +16  [ _vptr(D 段)  ]       +24 [ D.b ]
  +32  [ _vptr(A 段)  ]       +40 [ D.a ]   +48 [ D.d ]
     |                          |              |
     |                          |              +--> _ZTV1E 的 A 段: [ott=-32][_ZTI1E][thunk(-16) -> D::f]
     |                          +-----------------> _ZTV1E 的 D 段: [ott=-16][_ZTI1E][B::h][D::f]
     +--------------------------------------------> _ZTV1E 主表:      [ott=0][_ZTI1E][Y::g]

thunk -16 的来历（通用式）：
  调用方 A* ⇒ this = &E + 32
  目标 D::f 需要            &E + 16
  调整量 = 16 - 32 = -16        （旧口径取"段偏移取反" ⇒ -32，错）

虚表组的段序 = [主表][D 段][A 段]
  主表段  isPrimary, vptr 写给 +0
  D 段    直接次基类，vptr 写给 +16
  A 段    随 D 继承（owner=D, offsetInOwner=16），vptr 写给 +32
```

## §7 边界与观测点

- 虚继承的 vbase 偏移、构造期 construction vtable、协变返回的双调整、虚析构成对槽位 ——
  均未做（N4 原文另列）。
- EBO（空基类优化）与基类尾部填充复用未做：空基类仍占 1 字节；派生类字段不复用
  基类尾部 padding。`sizeof` / `alignof` 仍是内部量，**语法层没有**（L1 批）。
- 菱形下同一基类两个子对象：段按自己的路径解析（已对），但 RTTI 基类表与
  `subobjectOffsets` 仍是"先到先得"，不区分两个同名子对象。
- `verifyVTableGroup` 只查三条结构性事实，不查"槽序是否与 clang 相同"
  （那要靠单测 `PrimarySlotOrderFollowsDeclaration` 与集成对拍）。
- 日志观测点：`Total size: N bytes, alignment: M byte(s)`、
  `#<i> primary|secondary '<X>' vptr@+N ott=M addr=_ZTV+K`、
  `slot @addr+N (_ZTV+K) → <类>::<槽名>`；汇编观测点：`_ZTV` 段头 `.quad ott`、
  槽 `.quad`、thunk 体 `addq $常量, %rdi`。

## 演进记录

| 日期 | 版本 | 变化 |
|---|---|---|
| 2026-12-08 | v1 | N4：段为唯一表示 + 槽字节偏移 + thunk 通用式 + 一次定稿 + 对齐模型 + 三条例行断言；9 单测、2 集成、5 突变 |
