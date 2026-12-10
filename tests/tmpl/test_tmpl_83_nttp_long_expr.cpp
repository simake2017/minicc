// =============================================================================
// 测试：折出的常量表达式保留整型形态（[temp.param]/6 的 auto 反推）
// =============================================================================
// 理论点：
//   - [expr.arith.conv]/1：`4L + 1` 的结果类型是 **long**（取较宽者），不是 int。
//     折叠器折出字面量时若不带上这个形态，`K<4L + 1>` 与 `K<5>` 会撞成同一个
//     实例键 —— 而 [temp.param]/6 的 `template<auto N>` 恰恰按**实参自身形态**
//     推导：clang 里前者得到 long 5、后者得到 int 5，是两个不同特化。
//   - 对照 `template<int N>`：形参类型写死 int，[temp.arg.nontype]/1 的值位
//     整型转换把 long 5 转成 int 5 —— 同一个值、不同类型的形参，转换是**对的**，
//     不能被当成合并的证据。
// 预期行为（minicc 与 clang++-18 -std=c++20 同值）：
//   A<4L + 1> ⇒ N 推导为 long 5
//   B<4L + 1> ⇒ 转换后 int 5
//   A<5>      ⇒ N 推导为 int 5（与第一行是【两个】实例）
//   返回 5*100 + 5*10 + 5 = 555 → 555 % 256 = 43
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_tmpl_83_nttp_long_expr) { minicc_gtest_body(); }
#endif

template<auto N>
struct A {
    int get() { return N; }
};

template<int N>
struct B {
    int get() { return N; }
};

int main() {
    A<4L + 1> a;   // auto 形参 ⇒ long 5
    B<4L + 1> b;   // int 形参 ⇒ 值位转换后 int 5
    A<5>      c;   // auto 形参 ⇒ int 5（与 a 不是同一实例）

    return a.get() * 100 + b.get() * 10 + c.get();   // 555 % 256 = 43
}
