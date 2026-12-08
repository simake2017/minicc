// =============================================================================
// 测试：覆写【次基类】的虚函数，主表也要占一槽（BUGS.md B80）
// =============================================================================
// 理论点：
//   - Itanium C++ ABI §2.5.2 对"主表里给谁留槽"只有一条例外：
//       "There is an entry for any virtual function declared in a class, whether it
//        is a new function or overrides a base class function, unless it overrides
//        a function from the primary base, and conversion between their return
//        types does not require an adjustment."
//     ⇒ 例外只覆盖【主基类】。覆写次基类的虚函数必须在主表**新增一格**（直接填
//       本类实现），同时在次基类那段里填 thunk —— 两处都是这份 ABI 的要求。
//   - 漏掉主表那格时，静态类型最派生的调用**碰巧**还能跑：编译器在主表搜不到槽，
//     退化成直接调用本类实现，结果与虚调用相同。所以只有**再派生一层**才显形：
//     `E : D` 覆写同一个函数后，经 `D*` 的调用仍直接跳到 `D::g` —— 静默错答。
//   - clang 对照：clang/lib/AST/VTableBuilder.cpp:1442（同一段注释逐字引用 ABI），
//     槽序 = 继承槽在前、本类新声明按声明顺序追加。
// 预期行为：
//   - `D : A, B` 覆写次基类 B 的 `g` ⇒ `_ZTV1D` 主表比 A 的槽数多一格
//   - `E : D` 覆写 `g` ⇒ 经 `D*` 调用派发到 `E::g`，运行返回 231
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_mi_14_secondary_override_primary_slot) { minicc_gtest_body(); }
#endif
struct A {
    virtual int f() { return 10; }
};

struct B {
    virtual int g() { return 20; }
};

struct D : A, B {
    int g() { return 200; }        // 覆写的是【次基类】B 的虚函数 ⇒ 主表也要一格
};

struct E : D {
    int g() { return 231; }        // 本用例的观测点：D* 上必须派发到这里
};

int main() {
    E e;
    D* pd = &e;
    return pd->g();
}
