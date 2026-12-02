// =============================================================================
// 测试（错误用例）：访问控制 —— private **静态**数据成员也必须经判据
// =============================================================================
// 理论点：
//   · [class.access]/1：`static` 成员并不因为"不占对象内存"就变得可见 ——
//     它的访问级别与普通成员同一套规则。
//   · ★ 本条钉住的是一条**实测抓出来的绕行路**：静态成员的符号在全局符号表里
//     是【扁平键】`A::s`（`semantic_analyzer.cpp` 的 `m_symbolTable.define(fullName)`），
//     所以类外的 `A::s` 走的是 `inferVar` 的普通符号查找，**根本不经过类作用域** ——
//     修前 `inferMember` 里那几处判据一个都拦不住它（BUGS.md B67 的 m5/m7 突变）。
//   · 判据与"存在性"分工不变：符号照样在（定义登记不看 access），
//     被拒的是【类外取它】这件事。
// 预期行为：rc=1，报错文案
//   's' is a private member of 'A'
// （clang++-18 原文：error: 's' is a private member of 'A'）
// 对照 clang：clang++-18 -std=c++20 同样 rc=1，文案逐字相同。
// =============================================================================

class A {
    static int s;               // class 默认 private
public:
    static int init() { return 1; }
};

int A::s = 5;                   // 类外定义（给存储）—— 定义登记不看 access

int main() {
    return A::s;                // ✗ 类外取 private 静态成员 ⇒ Semantic Error
}
