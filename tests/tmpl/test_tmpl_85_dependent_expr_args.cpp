// =============================================================================
// 测试：依赖表达式出现在模板实参与数组尺寸位（[temp.arg.nontype]）
// =============================================================================
// 理论点：
//   - 模板实参的值可以是【依赖表达式】：`Buf<M + 1>` 里的 M 是外层 NTTP 形参。
//     替换引擎若只递归 TypePtr 骨架，值实参里的表达式会被原样带过，
//     实例化时折叠器拿到未绑定的形参名，报「不是常量表达式」。
//   - 数组尺寸同理：`int a[N]` 的 N 挂在 Type::arraySizeExpr（ExprPtr）上，
//     不是类型节点。它必须和元素类型一起替换，尺寸才能折叠。
//   - 对照 clang：TemplateArgument 的 Integral 形态可能持有 Expr*，
//     TreeTransform::TransformTemplateArgument 先 transform 再延迟求值；
//     ConstantArrayType 的尺寸表达式也在 TransformType 里一起 Rebuild。
// 预期行为（minicc 与 clang++-18 -std=c++20 同值）：
//   Holder<3>  ⇒ Buf<3 + 1> = Buf<4>，a[3] 合法
//   Arr<5>     ⇒ int a[5]，a[4] 合法
//   Holder<7>  ⇒ Buf<8>
//   返回 7*1 + 11*2 + 13*3 + 17*4 = 136
// 关键日志：
//   [subst] ★ NTTP value substitution: VarExpr 'M' → IntLiteral 3
//   [subst] ★ 值实参的依赖表达式已替换（求值留到实例化）
//   [subst] ★ 数组尺寸表达式已替换（形参 → 实参）
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_tmpl_85_dependent_expr_args) { EXPECT_EQ(minicc_gtest_body(), 136); }
#endif

template<int N>
struct Buf {
    int a[N];
};

template<int M>
struct Holder {
    Buf<M + 1> b;
};

template<int N>
struct Arr {
    int a[N];
};

int main() {
    Holder<3> h;
    h.b.a[3] = 7;        // 尺寸 4 ⇒ 下标 3 是最后一格
    h.b.a[0] = 11;

    Arr<5> x;
    x.a[4] = 13;         // 尺寸 5 ⇒ 下标 4 是最后一格

    Holder<7> g;
    g.b.a[7] = 17;       // 尺寸 8

    return h.b.a[3] * 1 + h.b.a[0] * 2 + x.a[4] * 3 + g.b.a[7] * 4;   // 136
}
