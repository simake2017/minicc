// =============================================================================
// 测试（正例）：限定拼写的类内成员类型（别名 / 嵌套类）
// =============================================================================
// 理论点：
//   · [basic.lookup.qual]/1：限定名逐段在前段落到的作用域里查；`A::B::C` 的
//     成员名是末段 `C`，登记名 = 当前类 + "::" + 成员名（与 injected-class-name
//     的 self 判据 `registered == cls` 同一口径，BUGS.md B93，docs/learn/82）。
//   · 修前 lookupVisibleType ② 的别名 / 嵌套类分支用完整 `name` 查表
//     （`typeAliases.find("A::B::C")` 键是 "C" 落空、`qualified` 拼成
//     `A::B::A::B::C`）⇒ 只能靠后段限定名分支兜底，日志走 [sema:nested]。
//   · 修后直接命中 [sema:alias] / [sema:nested] 类作用域分支。
//
// 预期行为（返回值编码期望，全对 rc=3）：
//   b.c->v == 3   （`using C = A::B; A::B::C* c;` 别名限定自引用）  +1
//   o.p->w == 7   （`Outer::Inner* p;` 嵌套类限定引用）             +2
//
// 对照 clang：clang++-18 -std=c++20 编译本文件，退出码一致（3）。
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_basics_67_qualified_member_type) { minicc_gtest_body(); }
#endif

namespace A {
struct B {
    using C = A::B;
    A::B::C* c;      // 限定拼写的别名引用
    int v;
};
}

struct Outer {
    struct Inner { int w; };
    Outer::Inner* p; // 限定拼写的嵌套类引用
};

int main() {
    int rc = 0;

    A::B b;
    b.v = 3;
    b.c = &b;
    if (b.c->v == 3) rc = rc + 1;

    Outer::Inner i;
    i.w = 7;
    Outer o;
    o.p = &i;
    if (o.p->w == 7) rc = rc + 2;

    return rc;
}
