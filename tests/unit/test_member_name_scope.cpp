// =============================================================================
// tests/unit/test_member_name_scope.cpp —— 成员名字的作用域边界
// =============================================================================
// 考察理论点：
//   · [basic.lookup.unqual]/6：成员名在**类作用域内**可见，类外不可见
//     —— `struct A { int f(); }; int main() { f(); }` 是
//     `use of undeclared identifier 'f'`，不是"能不能访问"的问题。
//   · [basic.lookup.unqual]/7：类内非限定查找**先查类作用域（含基类）**，
//     找到即停；因此类内裸调用 `f()` 与 `a.f()` 必须走同一张类方法表。
//   · ★ 与访问控制（[class.access]）是两条判据：访问控制管"看见之后能不能用"，
//     作用域管"这个名字在这里可不可见"。public 方法在类外依然不可见。
//
// 曾经的两处缺口（BUGS.md B70/B71）：成员方法在 m_functionMap 里也占了**裸名键**，
// 于是类外裸调用成员方法被静默接受并发射成员调用（`this` 未传 ⇒ SIGSEGV）。
// 现在键空间唯一标识声明：自由函数用裸名，成员方法只用 `类::方法`。
//
// 断言的是【性质】而非拼写：
//   ① 类外裸调用成员方法 ⇒ 拒收（文案与 clang 逐字相同）；
//   ② 类内裸调用 ⇒ 通过，且发射的是**类内那个方法**的符号；
//   ③ 派生类裸调用基类方法 ⇒ 通过（类作用域查找沿基类链推进）；
//   ④ 类外裸调用同名**自由函数** ⇒ 通过，且发射的是自由函数的符号（没被成员抢走）。
//
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='MemberNameScope.*'
// =============================================================================

#include <gtest/gtest.h>

#include "codegen.h"
#include "lexer.h"
#include "parser.h"
#include "semantic_analyzer.h"
#include "obs_helpers.h"

#include <string>

using namespace minicc;

namespace {

// 跑完整前端，回传生成的汇编文本（语义/语法错误以 std::runtime_error 抛出）。
std::string compileToAsm(const std::string& src) {
    StdoutCapture cap;
    Lexer lexer(src);
    Parser parser(lexer.tokenizeAll());
    auto unit = parser.parseTranslationUnit();
    SemanticAnalyzer sema;
    sema.analyze(unit);
    CodeGen cg;
    return cg.generate(unit, sema.getClassTypes(), sema.getFunctions());
}

std::string compileError(const std::string& src) {
    try {
        compileToAsm(src);
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return {};
}

} // namespace

// =============================================================================
// ① 类外裸调用成员方法 ⇒ 拒收
//    clang++-18: error: use of undeclared identifier 'f'
//    ★ 修前：编译 rc=0，运行 SIGSEGV（this 是垃圾指针）。
// =============================================================================
TEST(MemberNameScope, BareCallToMemberFromOutsideRejected) {
    const std::string msg = compileError(R"(
        struct A { int f() { return 1; } };
        int main() { return f(); }
    )");
    EXPECT_NE(msg.find("use of undeclared identifier 'f'"), std::string::npos) << msg;
}

// =============================================================================
// ② 类内裸调用 ⇒ 通过，且发射类内方法的符号
//    [basic.lookup.unqual]/7：类作用域先于外层，找到即停。
// =============================================================================
TEST(MemberNameScope, BareCallInsideClassUsesClassScope) {
    const std::string asmText = compileToAsm(R"(
        struct A { int f(int x) { return x + 100; } int g() { return f(5); } };
        int main() { A a; return a.g(); }
    )");
    EXPECT_NE(asmText.find("callq A_f_1"), std::string::npos)
        << "类内裸调用应发射类方法 A_f_1";
}

// =============================================================================
// ②' ★ 类内裸调用在 Sema 里被改写为 `this->f(...)` 形态（MemberExpr callee）
//    这条钉住的是【改写】本身，不是汇编文本：VarExpr callee 在 CodeGen 里按普通
//    函数发射（实参从 %rdi 起），而被调方第一个参数是 this ⇒ 带参调用整体错位
//    （实测 `f(2)` 得 1 而非 3，BUGS.md B72）。断言 AST 形态最直接。
// =============================================================================
TEST(MemberNameScope, BareCallIsRewrittenToThisMemberCallee) {
    StdoutCapture cap;
    Lexer lexer(R"(
        struct A { int f(int x) { return x + 1; } int g() { return f(2); } };
        int main() { A a; return a.g(); }
    )");
    Parser parser(lexer.tokenizeAll());
    auto unit = parser.parseTranslationUnit();
    SemanticAnalyzer sema;
    sema.analyze(unit);

    FuncDeclPtr g;
    for (auto& f : sema.getFunctions()) {
        if (f->name == "g" && f->ownerClassName == "A") { g = f; break; }
    }
    ASSERT_NE(g, nullptr) << "应找到 A::g";
    ASSERT_NE(g->body, nullptr);
    ASSERT_FALSE(g->body->statements.empty());

    auto ret = std::static_pointer_cast<ReturnStmt>(g->body->statements.front());
    ASSERT_NE(ret, nullptr);
    ASSERT_NE(ret->value, nullptr);
    ASSERT_EQ(ret->value->kind, NodeKind::Call);

    auto call = std::static_pointer_cast<CallExpr>(ret->value);
    EXPECT_EQ(call->callee->kind, NodeKind::Member)
        << "类内裸调用应被改写成 this->f(...)（MemberExpr callee），否则实参错位";
    auto mem = std::static_pointer_cast<MemberExpr>(call->callee);
    EXPECT_EQ(mem->memberName, "f");
    EXPECT_FALSE(mem->resolvedCalleeSymbol.empty()) << "符号应由 Sema 回填";
}

// =============================================================================
// ③ 派生类裸调用基类方法 ⇒ 通过（类作用域查找沿基类链推进）
// =============================================================================
TEST(MemberNameScope, DerivedBareCallSeesBaseMethod) {
    const std::string asmText = compileToAsm(R"(
        struct B { int pf(int x) { return x * 3; } };
        struct D : B { int use() { return pf(4); } };
        int main() { D d; return d.use(); }
    )");
    EXPECT_NE(asmText.find("callq B_pf_1"), std::string::npos)
        << "派生类裸调用应命中基类方法 B_pf_1";
}

// =============================================================================
// ④ 同名自由函数与成员方法并存时，类外裸调用的是**自由函数**
//    ★ 这条钉住"成员方法不再占裸名键"：修前裸名键被最后注册的成员覆盖，
//      类外 `f()` 会发射 `A_f`（需要 this ⇒ 崩溃）。
// =============================================================================
TEST(MemberNameScope, FreeFunctionWinsWhenCalledFromOutside) {
    const std::string asmText = compileToAsm(R"(
        int f() { return 7; }
        struct A { int f() { return 1; } };
        int main() { return f(); }
    )");
    EXPECT_NE(asmText.find("callq f"), std::string::npos)
        << "类外裸调用应发射自由函数 f";
    EXPECT_EQ(asmText.find("callq A_f"), std::string::npos)
        << "类外裸调用不得发射成员方法 A_f";
}
