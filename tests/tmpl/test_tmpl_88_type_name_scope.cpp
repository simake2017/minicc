// =============================================================================
// 测试：类型名解析按声明语境换算登记名（模板实例化 / 命名空间短名）
// =============================================================================
// 考察理论点：
//   [basic.lookup.unqual]/7 的非限定查找从【声明所在的作用域】出发、逐级外溯；
//   本仓的名字表 ParseScopeTable::canonical 用显式 startPath 表达"从哪出发"。
//   模板实例化在 main（全局）里按需触发时，克隆类的登记名 `N::D_int` 仍带着
//   命名空间前缀 —— 层链外溯回到 `N::` 就能找到短名 `C` 的登记名 `N::C`。
//   ★ 修前：m_currentNamespace 是空串，短名直接落空 ⇒ unknown type name 'C'。
//
// 预期行为（返回值编码期望，全对 rc=127）：
//   d.c.v  == 5   （q1：命名空间模板字段短名 C）      +1
//   d.f()  == 3   （r2：模板方法体内短名 C）          +2
//   e.i.x  == 7   （e2：实例嵌套类短名 Inner / E）    +4
//   s.d.c.v== 11  （s2：命名空间内短名模板 id D<int>）+8
//   b.i.v  == 13  （r1：外层类嵌套类型被模板引用）    +16
//   ab.c.v == 17  （r4：两层命名空间模板字段短名 C）  +32
//   ea.c.v == 19  （e3：模板实例类内别名短名 X）      +64
//
// 对照 clang：clang++-18 -std=c++20 编译本文件，退出码一致（127）。
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_tmpl_88_type_name_scope) { minicc_gtest_body(); }
#endif
#ifdef __clang__
#include <type_traits>
#include <utility>
#endif

namespace N {
struct C { int v; };
template<class T> struct D {
    C c;
    int f() { C local; local.v = 3; return local.v; }
};
template<class T> struct E {
    struct Inner { int x; };
    Inner i;
};
template<class T> struct AliasHolder {
    using X = C;
    X c;
};
struct S { D<int> d; };
}

namespace A { namespace B {
struct C { int v; };
template<class T> struct D { C c; };
} }

struct Outer {
    struct Inner { int v; };
    template<class T> struct Box { Inner i; };
};

int main() {
    int rc = 0;

    N::D<int> d;
    d.c.v = 5;
    if (d.c.v == 5) rc = rc + 1;
    if (d.f() == 3) rc = rc + 2;

    N::E<int> e;
    e.i.x = 7;
    if (e.i.x == 7) rc = rc + 4;

    N::S s;
    s.d.c.v = 11;
    if (s.d.c.v == 11) rc = rc + 8;

    Outer::Box<int> b;
    b.i.v = 13;
    if (b.i.v == 13) rc = rc + 16;

    A::B::D<int> ab;
    ab.c.v = 17;
    if (ab.c.v == 17) rc = rc + 32;

    N::AliasHolder<int> ea;
    ea.c.v = 19;
    if (ea.c.v == 19) rc = rc + 64;

    return rc;
}
