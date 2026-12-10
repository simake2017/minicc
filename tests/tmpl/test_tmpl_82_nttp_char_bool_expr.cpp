// =============================================================================
// 测试：布尔/字符字面量组成的非类型模板实参（[expr.const] 的常量表达式面）
// =============================================================================
// 理论点：
//   - [conv.prom]/2,6：bool 与 char 参与算术前先提升为 int，所以 `true + 1`
//     与 `'A' + 1` 都是【int 的】常量表达式，不是 bool/char —— 与 `4 + 1` 同性质。
//   - 两道工序缺一不可：parser 必须先认出「字面量后面跟运算符」是表达式
//     （否则整条 `K<true + 1>` 退回比较链，报「未声明标识符」）；
//     折叠器必须认 BoolLiteral / CharLiteral 节点（否则 parser 放行了也折不出来）。
//   - 单字面量 `K<true>` / `K<'a'>` 仍走各自的专用分支（形态是 bool / char，
//     Itanium 编码不同）—— 本用例不覆盖它们，零漂移由单测钉住。
// 预期行为（minicc 与 clang++-18 -std=c++20 同值）：
//   K<true + 1>      ⇒ 2
//   K<'A' + 1>       ⇒ 66   （'A' = 65）
//   K<true && false> ⇒ 0    （逻辑运算折成 bool 字面量）
//   K<true ? 7 : 9>  ⇒ 7    （三元死分支消除）
//   K<'b' - 'a'>     ⇒ 1
//   K<true * 3 + 1>  ⇒ 4
//   返回 2*1 + 66*2 + 0*3 + 7*4 + 1*5 + 4*6 = 191
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_tmpl_82_nttp_char_bool_expr) { minicc_gtest_body(); }
#endif

template<int N>
struct K {
    int get() { return N; }
};

int main() {
    K<true + 1>      x1;   // 2
    K<'A' + 1>       x2;   // 66
    K<true && false> x3;   // 0
    K<true ? 7 : 9>  x4;   // 7
    K<'b' - 'a'>     x5;   // 1
    K<true * 3 + 1>  x6;   // 4

    int r = x1.get() * 1 + x2.get() * 2 + x3.get() * 3
          + x4.get() * 4 + x5.get() * 5 + x6.get() * 6;
    return r;              // 191
}
