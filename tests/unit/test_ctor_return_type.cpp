// =============================================================================
// tests/unit/test_ctor_return_type.cpp —— 构造函数的身份：type 决定，名字不决定
// =============================================================================
// 考察理论点：
//   · [class.ctor]/1："A constructor shall not have a return type." —— 名字等于
//     注入类名（injected-class-name）却带了返回类型，那不是方法，是**非法的构造函数**。
//   · ★ 判据单点：构造函数身份由【节点类型】（ConstructorDecl）承载，不按名字认 ——
//     kind 写在 ConstructorDecl() 的构造函数里（include/ast.h:707），
//     全仓七处造点（parser 2 / 合成 3 / 模板克隆 2）都造的是对的类型。
//     2026-11-29 之前 Sema 的「有无显式构造」判据里还留着一句 `name == ownName`
//     兜底，实测在合法程序上恒不承重；它拦下的唯一形态是 `int T();`，
//     而那条现在由 parser 在更上游按 [class.ctor]/1 干净拒收（BUGS.md B69）。
//
// 断言的是【性质】而非拼写：
//   ① 带返回类型的构造函数 ⇒ parser 拒收，文案与 clang 逐字相同；
//   ② 名字不像类名的方法 ⇒ 不误伤（判据只在"名字 == 类裸名"时才判）；
//   ③ ★ 合成判据只看 kind：`struct S { int v; };` 照样合成默认构造与析构，
//      且不存在"普通 FunctionDecl 却叫 S"的成员 —— 名字兜底删除后这条必须仍然成立。
//
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='CtorDecl.*'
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

// 跑完整前端；语义/语法错误以 std::runtime_error 抛出（Parser::error / Sema::error）。
void compile(const std::string& src) {
    StdoutCapture cap;
    Lexer lexer(src);
    Parser parser(lexer.tokenizeAll());
    auto unit = parser.parseTranslationUnit();
    SemanticAnalyzer sema;
    sema.analyze(unit);
    CodeGen cg;
    cg.generate(unit, sema.getClassTypes(), sema.getFunctions());
}

// 期望拒收：回传错误文案（不拒收则回传空串 —— 断言当场变红）。
std::string compileError(const std::string& src) {
    try {
        compile(src);
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return {};
}

} // namespace

// =============================================================================
// ① 构造函数带返回类型 ⇒ 拒收，文案与 clang 逐字相同
//    clang++-18: error: constructor cannot have a return type
//    ★ 修前它被当成普通方法，诊断落在**链接期**（`T::T` 未定义）—— BUGS.md B69。
// =============================================================================
TEST(CtorDecl, ReturnTypeRejected) {
    const std::string msg = compileError(R"(
        struct T { int T(); };
        int main() { T t; return 0; }
    )");
    EXPECT_NE(msg.find("constructor cannot have a return type"), std::string::npos) << msg;
}

// =============================================================================
// ② 名字不像类名的方法 ⇒ 不误伤
//    判据只在"名字 == 类裸名"时才触发，普通方法带返回类型是合法的。
// =============================================================================
TEST(CtorDecl, OrdinaryMethodWithReturnTypeAllowed) {
    EXPECT_EQ(compileError(R"(
        struct A { int v; A clone() { A r; r.v = 3; return r; } };
        int main() { A a; return 0; }
    )"), "");
}

// =============================================================================
// ③ ★ 合成判据只看 kind：默认构造与析构照样合成，且没有"普通函数叫类名"的成员
//    这条钉住"删掉名字兜底之后仍然对" —— 判据若退回按名字认，这里立刻变红。
// =============================================================================
TEST(CtorDecl, SynthesisJudgedByKindNotName) {
    StdoutCapture cap;
    Lexer lexer(R"(
        struct S { int v; };
        int main() { S s; s.v = 1; return s.v; }
    )");
    Parser parser(lexer.tokenizeAll());
    auto unit = parser.parseTranslationUnit();
    SemanticAnalyzer sema;
    sema.analyze(unit);

    auto& decls = sema.getClassDecls();
    auto it = decls.find("S");
    ASSERT_NE(it, decls.end());

    // 数默认构造（而非全部构造）：拷贝/移动构造也是 ConstructorDecl（B66 的合成品），
    // 所以"构造节点总数"是 3，不是 1。
    int defaultCtors = 0, dtors = 0, functionsNamedLikeClass = 0;
    for (auto& m : it->second->methods) {
        if (m->kind == NodeKind::Constructor &&
            std::static_pointer_cast<ConstructorDecl>(m)->isDefaultCtor) ++defaultCtors;
        if (m->kind == NodeKind::Destructor) ++dtors;
        if (m->kind == NodeKind::Function && m->name == "S") ++functionsNamedLikeClass;
    }
    EXPECT_EQ(defaultCtors, 1) << "应合成恰好一个默认构造";
    EXPECT_EQ(dtors, 1) << "应合成恰好一个默认析构";
    EXPECT_EQ(functionsNamedLikeClass, 0)
        << "不该存在'普通函数却叫类名'的成员（判据必须只看 kind）";
}
