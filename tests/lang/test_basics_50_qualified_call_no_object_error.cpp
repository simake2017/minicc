// =============================================================================
// tests/lang/test_basics_50_qualified_call_no_object_error.cpp
// 非静态成员函数的限定调用：没有对象 ⇒ 必须拒收
// =============================================================================
// 预期行为：rc=1（编译失败），诊断文案与 clang++-18 逐字一致
//   clang: error: call to non-static member function without an object argument
//   minicc: [ERROR] [Semantic Error] 24:15: call to non-static member function
//           without an object argument（位置也一致：锚在限定名末段 `f`）
//
// 考察理论点：
//   · [expr.ref]：非静态成员函数必须经由对象调用（`a.f()` / `this->f()` /
//     类内裸 `f()` —— 最后一种由 [class.member.lookup] 补隐式 this）。
//   · 限定调用 `A::f()` 剥掉限定者后是"起点类 A + 裸名 f"：若 A 不是当前类
//     （也不是当前类的基类），就没有可用的 this ⇒ 非法。
//   · ★ 修前这条**静默编译通过**并按普通函数发射 `A_f`，运行期把 %rdi 的实参
//     当成 this —— 与 B70 同族（"看起来能用"比"报错"更危险）。
// =============================================================================

struct A {
    int f() { return 7; }
};

int main() {
    return A::f();     // ← 没有对象，应为编译错误
}
