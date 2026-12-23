// =============================================================================
// 测试：名字开头的非类型模板实参（[temp.arg]p2 的类型/表达式分界）
// =============================================================================
// 理论点：
//   - [temp.arg]p2：「In a template-argument, an ambiguity between a type-id and
//     an expression is resolved to a type-id」—— 歧义【解为】type-id，但前提是
//     这一位**真的能读成一条完整的 type-id**。`a + 1` 读到 `a` 就断了（下一个是
//     '+'，不是 ','/'>'），所以它不是 type-id，而是常量表达式。
//   - 名字表先挡一道：`Box<a>` 中 a 登记为纯值名（ScopeBit::Value）⇒ Parser
//     直接按常量表达式解析（Parser::isValueOnlyName）；其余名字仍靠「试探解析
//     的 type-id 是否停在 ','/'>' 上」分界（clang 的 ParseTemplateArgument 同样
//     先 isCXXTypeId，不成再 ParseConstantExpressionInExprEvalContext）。
//   - 单名 `Box<a>` 由单测 BareValueNameBecomesValueArg 单独钉住，这里只压
//     「带运算符」的四张脸。
// 预期行为（minicc 与 clang++-18 -std=c++20 同值）：
//   Box<a + 1>     ⇒ 6    （二元加）
//   Box<a * 2>     ⇒ 10   （二元乘）
//   Box<-a>        ⇒ -5   （一元负号 + 名字，不是「负整数字面量」特例）
//   Box<a ? b : a> ⇒ 2    （三元，b < a）
//   返回 6 + 100 - 500 + 2000 = 1606 → 1606 % 256 = 70
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_tmpl_80_nttp_expr_name_forms) { minicc_gtest_body(); }
#endif

const int a = 5;
const int b = 2;

template<int N>
struct Box {
    int get() { return N; }
};

int main() {
    Box<a + 1>     x1;   // 6
    Box<a * 2>     x2;   // 10
    Box<-a>        x3;   // -5
    Box<a ? b : a> x4;   // 2

    int r = x1.get() + x2.get() * 10 + x3.get() * 100 + x4.get() * 1000;
    return r;            // 1606 % 256 = 70
}
