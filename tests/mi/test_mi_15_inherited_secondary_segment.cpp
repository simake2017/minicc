// =============================================================================
// 测试：次表段要随继承整段搬进派生类的 _ZTV（BUGS.md B81）
// =============================================================================
// 理论点：
//   - 一张 _ZTV 是**一整组**表段：主表段 + 每个多态次基类一段（Itanium C++ ABI
//     §2.5.2 称之为 virtual table group），不是"主表 + 派生类自己的次表"。
//   - `struct D : A, B` 里 B 子对象住在 D 内部；`struct E : D` 里它照样住在 E 内部，
//     所以 B 段也必须出现在 `_ZTV1E` 里，表头的 offset-to-top 与 thunk 的调整量
//     都按 B 在**E 里**的偏移算。
//   - 次表段若挂在"直接基类子对象"上，就只能表达第一种形态：E 的 bases 里只有 D，
//     B 段整段丢失 ⇒ `B* pb = &e; pb->h()` 读到从未安装过的 vptr。
//     本仓病灶正是这个数据结构（BaseSubobject::entries → VTableSegment）。
//   - clang 对照：clang/lib/AST/VTableBuilder.cpp:VTableBuilder::AddVTable 递归为
//     每个多态基类建段，段的归属是"对象里那个子对象"，与是不是直接基类无关。
// 预期行为：
//   - `E : D { int extra; }`（E 自己没覆写）⇒ B* 上调用派发到 D::h，运行返回 200
//   - E 的 B 段表头 offset-to-top = -8（B 子对象在 E 里偏移 8）
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_mi_15_inherited_secondary_segment) { minicc_gtest_body(); }
#endif
struct A {
    virtual int f() { return 10; }
};

struct B {
    virtual int h() { return 31; }
};

struct D : A, B {
    int h() { return 200; }        // 覆写次基类的 h：D 的 B 段槽位指向本类实现
};

struct E : D {
    int extra;                     // E 自己不加虚函数，只把 D 的 B 段继承下来
};

int main() {
    E e;
    B* pb = &e;                    // 修前：E 的 _ZTV 里没有 B 段 ⇒ 读到野 vptr
    return pb->h();
}
