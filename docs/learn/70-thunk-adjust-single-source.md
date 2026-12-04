# 70. 多继承 this 调整量的单一来源

> 定位：`D : A, B` 里经 `B*` 调用被 D 覆写的虚函数时，`this` 指向 `D+16`，
> thunk 必须把它加回 `-16` 才能找到 `D`。这个 **-16 曾经在三处各算一遍**：
> Sema 的 `thunkAdjust`、CodeGen 次表头的 offset-to-top、以及 thunk 运行期读的
> `vptr[-2]`；其中 thunk 的形参 `thunkAdjust` **只写进注释**，是装饰不是判据。
> 本篇把计算收成一处，并让 thunk 用编译期常量（Itanium 的真实做法）。
> 源码锚点：Itanium C++ ABI §2.4（non-virtual thunk）；
> `clang/lib/CodeGen/CGVTables.cpp:CodeGenFunction::EmitThunk`。
> 关联：[多继承布局](17-multiple-inheritance-layout.md)（子对象偏移从哪来）、
> [vtable 槽挂声明句柄](54-vtable-slot-decl-handle.md)、
> [基类名口径](68-base-class-name-canon.md)（同族：名字/偏移都要单点换算）。

## §0 定位与能力清单

| 事实 | 修前 | 修后 |
|---|---|---|
| thunk 的调整量从哪来 | **运行期**读 `vptr[-2]` | 编译期常量 `addq $-16, %rdi` |
| `emitThunk(thunkAdjust)` 形参 | 只进 `emitComment`（形参是摆设） | 唯一消费点：立即数的值 |
| `-(int)base.offset` 写了几个地方 | **两处**（Sema `:2489`、CodeGen `emitVTable:321`） | **一处**（Sema `[relocate]` 的 `offsetToTop`） |
| 两处一旦漂移能否被发现 | 不能（表里是对的，标签和注释只会说谎） | 能（单测断言"表头值 == thunk 立即数"） |
| 行为（rc / 运行输出） | 正确 | **不变**（仅汇编形态变化） |

## 1 理论背景

**① 非虚继承的 this 调整是编译期常量。**

```text
   D 对象:   [ _vptr | A::x | (pad) | _vptr | B::y ]
   偏移:        0       8     12      16     24
                                          ↑
                        B* pb = &d  ⇒ pb 指这里（D+16）
   pb->g()  ⇒  取 pb->_vptr → 次表槽 0 → thunk
   thunk:      this += -16      ⇒ this 回到 D
               jmp D_g
```

子对象偏移在布局阶段就是静态已知的（除非虚继承 —— 那时才需要 vbase 偏移槽，
Itanium 用 `vcall` 或 vtable 里的 vbase offset 项处理）。所以 thunk 体就是
**`add + jmp` 两条指令**，没有内存读。

**② 三个"同一件事"的名字。**

| 名字 | 值 | 语义 |
|---|---|---|
| `BaseSubobject::offset` | +16 | 子对象在派生对象里的偏移（对象坐标） |
| `BaseSubobject::offsetToTop` | -16 | **from 子对象 to 最派生对象**（Itanium 的 offset-to-top） |
| `VTableEntry::thunkAdjust` | -16 | thunk 要加到 `this` 上的量 = offsetToTop |

三者是同一个物理量的三种视角；前两个必须同时产出（都在 `[relocate]` 阶段），
第三个是它在槽上的副本 —— 所以本篇让第三个**直接读第二个**。

## 2 病灶

```text
   修前（同一个 -16 有三条独立来源）：
   ┌─ Sema :2489   thunkAdjust  = -(int)base.offset ─→ thunk 标签名 / 日志
   ├─ CodeGen:321  .quad         = -(int)base.offset ─→ 次表头 offset-to-top
   └─ 运行时       rcx = vptr[-2]                     ─→ 真正加到 this 上的量
                     ↑ 由上面那行 .quad 提供
   ⇒ emitThunk 的形参 thunkAdjust 只出现在 emitComment 里：
     # thunk D_g_thunk16 → D_g (adjust=-16)      ← 说的
     movq (%rdi), %rax; movq -16(%rax), %rcx; addq %rcx, %rdi   ← 做的
   一旦某处改了（例如支持虚继承后 base.offset 变成运行期量），
   标签/注释与行为就会分叉，而**没有任何测试能看见**。
```

## 3 设计决策

### 3.1 计算点唯一：`[relocate]` 产出 `offsetToTop`

```cpp
// semantic_analyzer.cpp [relocate] 阶段（与 sub.offset 同一处）
sub.offset = alignTo(place, 8);
sub.offsetToTop = -static_cast<int>(sub.offset);   // ← 唯一计算点
```

`BaseSubobject` 新增字段 `offsetToTop`（`src/ast/type.h`），语义写在字段注释里。

### 3.2 三个消费点都读它

| 消费点 | 修前 | 修后 |
|---|---|---|
| Sema 覆写裁定 | `entry.thunkAdjust = -(int)base.offset;` | `entry.thunkAdjust = base.offsetToTop;` |
| CodeGen 次表头 | `.quad -(int)base.offset` | `.quad base.offsetToTop` |
| CodeGen thunk 体 | 读 `vptr[-2]`（形参没用） | `addq $thunkAdjust, %rdi` |

```asm
# 修后
D_g_thunk16:
    addq  $-16, %rdi      # 编译期常量
    jmp   D_g
```

### 3.3 为什么不留"运行期读 vptr[-2]"

- **正本清源**：真实 ABI 的 non-virtual thunk 就是常量加法；运行期读表是"能跑但不是它"。
- **可测试性**：读表时 thunk 与表头都在动，出错只能靠"运行值变"发现；
  常量形式下一步 `addq` 就能被单测钉住。
- **省一次访存**：`movq (%rdi),%rax; movq -16(%rax),%rcx` → `addq $-16,%rdi`。

★ offset-to-top 槽**仍然发射**（ABI 形状、将来虚继承与动态转换要用），只是不再由
thunk 消费 —— 所以它现在与 `thunkAdjust` 同源这件事必须由单测钉住，否则它会悄悄退化成摆设。

## 4 clang 源码对照

| clang 位置 | 干什么 | 本实现位置 |
|---|---|---|
| `CodeGenFunction::EmitThunk`（CGVTables.cpp） | 发 thunk：调整 `this` 后 `jmp` 目标 | `emitThunk`（codegen.cpp） |
| `CGF.EmitThisPtrAdjustment` / `ApplyNonVirtualAndVirtualOffset` | 非虚偏移是常量，虚偏移来自 vtable | 只做非虚（常量） |
| `ASTRecordLayout` 的 `getBaseClassOffset` | 子对象偏移的唯一权威 | `BaseSubobject::offset`（`[relocate]`） |
| `VTableLayout` / `VTableComponent` | 槽位描述（含调整量） | `VTableEntry::thunkAdjust` |

## 5 可复现实验

```bash
cd /root/cppproject/mycompiler && ./build.sh

cat > /tmp/mi.cpp <<'EOF'
struct A { int x; A() { x = 1; } virtual int f() { return 10; } };
struct B { int y; B() { y = 2; } virtual int g() { return 20; } };
struct D : A, B { D() : A(), B() { y = 7; } int f() { return x + 100; } int g() { return y + 200; } };
int main() { D d; A* pa = &d; B* pb = &d; return pa->f() + pb->g(); }   // 101 + 207 = 308 → 52
EOF
./minicc /tmp/mi.cpp -S -o /tmp/mi.s && grep -A3 '_thunk' /tmp/mi.s | head -6
#   addq  $-16, %rdi
#   jmp   D_g
./minicc /tmp/mi.cpp -o /tmp/mi && /tmp/mi; echo "rc=$?"        # 52（clang 同值）
clang++-18 -std=c++20 /tmp/mi.cpp -o /tmp/mic && /tmp/mic; echo "clang rc=$?"

./build-linux/unit_tests --gtest_filter='ThunkAdjust.*'         # 4 例
./tools/verify-thunk-adjust-mutations.sh                        # 3 条判据
```

## 6 边界（如实登记）

1. **虚继承的 thunk 未支持**（vbase 偏移是运行期量，需要 vtable 里的 vbase offset 槽）。
2. **thunk 不处理返回值调整**（Itanium 的 covariant-return thunk 需要 `this` 与返回指针
   同时调整；本仓协变返回本身未支持，见 B65）。
3. **次表段的首个非覆写槽不调整**（正确：调用方传的是基类 this，被调方正是基类实现）。
4. **`vptr[-2]` 仍被 emitThunk 之外的东西读**：目前没有别的消费点（`dynamic_cast` 走
   本仓 RTTI 表里的子对象偏移），所以该槽当前只保证"形状与值正确"。

## 7 测试与突变验证

- 单测 `tests/unit/test_thunk_adjust_single_source.cpp`（`ThunkAdjust.*` **4 例**）：
  ① thunk 用立即数、**不含** vptr 读取 ② 次表头值 == thunk 立即数（同源）
  ③ 主表段头为 0 ④ 单继承不发 thunk
- 集成正例 `test_basics_57_mi_thunk_adjust.cpp`（rc=**52**，双对拍 clang；
  ★ 覆写函数**读字段**，this 错位必然改值 —— 只返回常量就看不出来）
- 突变验证 `tools/verify-thunk-adjust-mutations.sh`：**3 条**，两侧全红：

| 突变 | 单测侧 | 集成侧（期望 0/52） |
|---|---|---|
| m1 thunk 立即数符号取反 | ①② | 运行 46 |
| m2 唯一计算点算错（`-offset-8`） | ①② | 运行 101 |
| m3 表头与 thunk 两处脱钩 | ①② | 运行 101 |

★ m3 是本批的正题：**表头对、thunk 错**仍然编译通过、链接通过，只有运行值变 ——
这正是"同一判据两份实现"的真实风险形态。

## 8 真实版多做了什么、为什么

- **covariant thunk**：返回指针也要调整，clang 用 `EmitCovariantThunk` 分两段
  （`this` 调整 + 返回调整）。
- **virtual thunk**：虚继承下 vbase 偏移运行期才知道，thunk 变成"读 vtable 的
  vbase offset 槽 → 再调整"。
- **多级 thunk 折叠**：clang 会把 thunk 指向 thunk 的情况折叠掉；本实现单层。

## 9 演进记录

- 2026-11-29：本篇落地（BUGS.md **B78**）。
  起点是用户看 `_ZTV` 布局图时提的两句：「**这里好像没有把字段算进去**」
  （答：`_ZTV` 内部偏移只由表头+槽数决定，字段在对象坐标里 —— 是对的）
  与「**而且外面已经算了 thunkAdjust 了**」—— 这句戳中了真问题：同一个 `-16`
  在 Sema、次表头、thunk 运行期三处各出现一次，而 thunk 的形参只进注释。
  ✓ 用户的"顺口一问"把一个**没有任何测试覆盖的静默风险**翻了出来。
