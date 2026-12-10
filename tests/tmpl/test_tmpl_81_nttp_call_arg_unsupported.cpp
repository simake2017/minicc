// =============================================================================
// 测试：`Box<foo()>` 的诊断必须指向实参（本批尚未支持 constexpr 函数求值）
// =============================================================================
// 理论点：
//   - [temp.arg.nontype]/1：[expr.const] 的常量表达式才能当非类型模板实参。
//     调用 constexpr 函数是**合法的**常量表达式（clang 接受，本文件在 clang 下
//     rc=0），但本仓的 ConstantFolder 只折字面量/二元/一元/三元/逗号/常量变量，
//     没有函数体解释执行 —— 所以此刻的正确答案是「认得出这是表达式，求不出值」。
//   - 本用例钉的是【诊断质量】，不是【功能】：修前 `foo` 被 parseType 吃成类型名，
//     整条 `Box<foo()> g;` 退化成比较链，报
//         error: use of undeclared identifier 'Box'
//     指在 `Box` 上，完全不提实参。修后报
//         error: non-type template argument is not a constant expression
//     指向实参位的常量求值。
// 预期行为：
//   - minicc：rc=1，文案 `non-type template argument is not a constant expression`
//   - clang++-18：rc=0（合法程序）—— 两者不同的部分已登记为待做功能，
//     故本文件进 CMakeLists 的 ITEST_EXCLUDES（不进 in-process 包装）。
// =============================================================================

template<int N>
struct Box {
    int get() { return N; }
};

constexpr int foo() {
    return 3;
}

int main() {
    Box<foo()> g;
    return g.get();
}
