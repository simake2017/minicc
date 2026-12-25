// =============================================================================
// 测试（错误用例）：类类型没有可用运算符时拒收，不静默落回内置算术
// =============================================================================
// 理论点：
//   · [over.binary]/1：类类型的二元运算只能经用户声明的 operator@ 完成；
//     没有可行候选时表达式非法，clang 报 invalid operands to binary expression。
//   · 如果静默按内置算术返回 int，错误会推迟到运行期，且类型系统失真。
// 预期行为：rc=1，诊断文案与 clang++-18 逐字一致
//   clang:  error: invalid operands to binary expression ('S' and 'S')
//   minicc: [ERROR] [Semantic Error] ...: invalid operands to binary expression ('S' and 'S')
// 对照 clang：clang++-18 -std=c++20 -fsyntax-only 同样失败。
// =============================================================================

struct S {
    int v;
};

int main() {
    S a;
    S b;
    a.v = 1;
    b.v = 2;
    return a + b;
}
