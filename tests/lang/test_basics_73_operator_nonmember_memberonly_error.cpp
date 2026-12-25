// =============================================================================
// 测试（错误用例）：operator[] 只能是成员函数
// =============================================================================
// 理论点：
//   · [over.oper]/1：operator[] / operator() / operator= 必须是类的非静态成员函数，
//     因为它们的左操作数语义绑定到对象自身（数组下标访问、函数调用、赋值）。
//   · 本仓在 Parser/Sema 阶段拒收，避免把它注册成普通自由函数后误匹配。
// 预期行为：rc=1，诊断文案与 clang++-18 对齐
//   clang:  error: overloaded 'operator[]' must be a non-static member function
//   minicc: [ERROR] [Parse Error] ...: overloaded 'operator[]' must be a non-static member function
// 对照 clang：clang++-18 -std=c++20 -fsyntax-only 同样失败。
// =============================================================================

struct S {
    int v;
};

int operator[](S a, int i) {
    return i;
}

int main() {
    return 0;
}
