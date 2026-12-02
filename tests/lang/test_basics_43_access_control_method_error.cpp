// =============================================================================
// 测试（错误用例）：访问控制 —— private **成员函数**（含 static 版本）
// =============================================================================
// 理论点：
//   · [class.access]/1：函数成员与数据成员同一套可见性规则 —— private 的
//     `int f();` 在类外调用就是 ill-formed，与它是不是 static 无关。
//   · ★ 本条钉住的绕行路：`A::sm()` 这种**限定调用**只经 `m_functionMap`
//     的扁平键（键就是 "A::sm"），连 `inferMember` 都不经过
//     （BUGS.md B67 的 m6/m8 突变）。判据必须在"选定声明之后"再落一次。
// 预期行为：rc=1，报错文案
//   'sm' is a private member of 'A'
// ★ 报的是【裸名】：clang 对 `A::sm` 也只说 'sm'，限定者由后半句
//   "member of 'A'" 表达（同一条文案口径，见 docs/learn/64 §3.4）。
// 对照 clang：clang++-18 -std=c++20 同样 rc=1，文案逐字相同。
// =============================================================================

class A {
    static int sm() { return 1; }   // class 默认 private
    int im() { return 2; }
public:
    static int ok() { return 3; }
};

int main() {
    return A::sm();                 // ✗ 类外调用 private 静态成员函数
}
