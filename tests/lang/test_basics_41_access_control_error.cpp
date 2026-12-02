// =============================================================================
// 测试（错误用例）：访问控制 —— 类外取 private 成员必须响亮拒收
// =============================================================================
// 理论点：
//   · [class.access]/1：private 成员只对【同一个类的成员】可见。类外的任何表达式
//     （自由函数、其他类、main）取到它都是 ill-formed。
//   · ★ 这一条以前在本实现里**完全不存在**（BUGS.md B67）：`AccessModifier`
//     只在 parser 里写、AST 里存，全仓没有一处读它做判定 ⇒ `a.v` 静默放行。
//     本用例钉住"沉默的缺口已经被堵上"，且文案与 clang 逐字相同。
//   · 与"存在性"的分工：字段仍然在布局里、静态成员仍然在符号表里
//     （定义登记不看 access，见单测 AccessControl.VisibilityIsJudgedAtUseSiteNotAtDefinition）；
//     这里拒收的是【取它】这件事，不是"它不存在"。
// 预期行为：rc=1，报错文案
//   'v' is a private member of 'A'
// （clang++-18 原文：error: 'v' is a private member of 'A'）
// 对照 clang：clang++-18 -std=c++20 同样 rc=1，文案逐字相同（列号可能差一位）。
// =============================================================================

class A {
    int v;                      // class 默认 private
public:
    A() { v = 1; }
    int get() { return v; }
};

int main() {
    A a;
    return a.v;                 // ✗ private 成员从类外取 ⇒ Semantic Error
}
