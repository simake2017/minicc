// =============================================================================
// tests/unit/test_qualified_member_type.cpp —— 限定拼写的类内成员类型 + 不完整成员拒收
// =============================================================================
// ① 定位：钉住两件相邻的事 ——
//    (a) lookupVisibleType ② 的别名 / 嵌套类分支：成员名取【最后一段】，
//        判据 `registered == cls + "::" + member` —— 裸名 `C` 与限定拼写
//        `A::B::C` / `B::C` 同一条判据，日志都走 [sema:alias] / [sema:nested]；
//    (b) 非静态数据成员不得为不完整类型（[class.mem.general]）：本类自身 /
//        前置声明 / 正在定义中的外层类都未完整，拒收并给 clang 同款文案
//        `field has incomplete type 'C' (aka 'A::B')`（BUGS.md B92/B93，docs/learn/82）。
// ② 源码锚点：
//    clang/lib/Sema/SemaDecl.cpp:CheckFieldType / RequireCompleteType
//    （成员类型必须完整，否则 error field has incomplete type）；
//    本仓 src/sema/semantic_analyzer.cpp:lookupVisibleType ② 与 processClassDecl 字段循环。
// ③ demo（实测，clang++-18 对拍）：
//       namespace A { struct B { using C = A::B; A::B::C* c; }; } ⇒ field: c : A::B*
//       struct A { using X = int; struct B { A::X* p; }; };     ⇒ field: p : int*
//       namespace A { struct B { using C = A::B; A::B::C c; }; } ⇒ rc=1（clang 同款文案）
//       struct A; struct B { A a; };                            ⇒ rc=1
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='QualifiedMemberType.*'
// =============================================================================

#include <gtest/gtest.h>

#include "lexer.h"
#include "obs_helpers.h"
#include "parser.h"
#include "semantic_analyzer.h"

#include <stdexcept>
#include <string>

using namespace minicc;

namespace {

struct Analysis {
    bool        failed = false;
    std::string message;
    std::string log;
};

Analysis analyze(const std::string& src) {
    Analysis out;
    StdoutCapture cap;
    try {
        Lexer lexer(src);
        Parser parser(lexer.tokenizeAll());
        auto unit = parser.parseTranslationUnit();
        SemanticAnalyzer sema;
        sema.analyze(unit);
    } catch (const std::exception& e) {
        out.failed  = true;
        out.message = e.what();
    }
    out.log = cap.str();
    return out;
}

bool has(const std::string& log, const std::string& needle) {
    return log.find(needle) != std::string::npos;
}

}  // namespace

// ── 类内别名用限定拼写引用自身：A::B::C* ⇒ [sema:alias]（不再靠限定名兜底）──
TEST(QualifiedMemberType, QualifiedSelfAliasField) {
    auto r = analyze(
        "namespace A { struct B { using C = A::B; A::B::C* c; }; }\n"
        "int main() { A::B b; return 0; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[sema:alias] A::B::C 在类 'A::B' 作用域内 ⇒ A::B")) << r.log;
    EXPECT_TRUE(has(r.log, "field: c : A::B*")) << r.log;
}

// ── 嵌套类引用外层类别名（限定拼写 A::X，沿 ownerClassName 链外溯到 A）──
TEST(QualifiedMemberType, QualifiedOuterAliasInNestedClass) {
    auto r = analyze(
        "struct A { using X = int; struct B { A::X* p; }; };\n"
        "int main() { A::B b; return 0; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[sema:alias] A::X 在类 'A' 作用域内 ⇒ int")) << r.log;
    EXPECT_TRUE(has(r.log, "field: p : int*")) << r.log;
}

// ── 嵌套类用限定拼写引用自身类成员：A::B ⇒ [sema:nested] ──
TEST(QualifiedMemberType, QualifiedNestedClassField) {
    auto r = analyze(
        "struct A { struct B {}; A::B* p; };\n"
        "int main() { A a; return 0; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[sema:nested] A::B 在类 'A' 作用域内 ⇒ A::B")) << r.log;
    EXPECT_TRUE(has(r.log, "field: p : A::B*")) << r.log;
}

// ── 回归：完整类做值成员仍放行 ──
TEST(QualifiedMemberType, CompleteClassFieldAccepted) {
    auto r = analyze(
        "struct A { int v; };\n"
        "struct B { A a; };\n"
        "int main() { return 0; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "field: a : A")) << r.log;
}

// ── 负例：自身类型值成员（裸名）⇒ field has incomplete type 'B' ──
TEST(QualifiedMemberType, SelfTypedFieldRejected) {
    auto r = analyze(
        "struct B { B b; };\n"
        "int main() { return 0; }\n");
    ASSERT_TRUE(r.failed);
    EXPECT_TRUE(has(r.message, "field has incomplete type 'B'")) << r.message;
}

// ── 负例：别名指向自身类 ⇒ 诊断带 aka（与 clang 逐字同形）──
TEST(QualifiedMemberType, AliasSelfTypedFieldRejectedWithAka) {
    auto r = analyze(
        "namespace A { struct B { using C = A::B; A::B::C c; }; }\n"
        "int main() { return 0; }\n");
    ASSERT_TRUE(r.failed);
    EXPECT_TRUE(has(r.message,
        "field has incomplete type 'A::B::C' (aka 'A::B')")) << r.message;
}

// ── 负例：前置声明的不完整类做值成员 ──
TEST(QualifiedMemberType, ForwardDeclaredFieldRejected) {
    auto r = analyze(
        "struct A;\n"
        "struct B { A a; };\n"
        "int main() { return 0; }\n");
    ASSERT_TRUE(r.failed);
    EXPECT_TRUE(has(r.message, "field has incomplete type 'A'")) << r.message;
}

// ── 回归：指向不完整类的指针 / 引用成员仍合法 ──
TEST(QualifiedMemberType, PointerToIncompleteAccepted) {
    auto r = analyze(
        "struct A;\n"
        "struct B { A* p; };\n"
        "int main() { return 0; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "field: p : A*")) << r.log;
}
