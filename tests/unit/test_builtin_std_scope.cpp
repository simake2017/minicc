// =============================================================================
// tests/unit/test_builtin_std_scope.cpp —— 内置 std shim 进解析期名字表
// =============================================================================
// ① 定位：钉住 std::false_type / std::true_type 的名字归属 —— 它们住在
//    ParseScopeTable 的 std 命名空间层里，与源码声明的类型走同一条 canonical
//    解析，而不是只躺在符号表里靠 ④ 兜底按 m_currentNamespace 拼名。
// ② 源码锚点：
//    clang/lib/Sema/SemaLookup.cpp:LookupQualifiedName（限定名逐段落 DeclContext）；
//    本仓 src/sema/semantic_analyzer.cpp 构造函数里的 std 层预置
//    （与 std::declval 同一处）+ src/sema/parse_scope.cpp:canonical。
// ③ 动机：registerBuiltins 只把 shim 写进符号表（键 "std::false_type"），
//    AST 里没有对应声明 ⇒ seedNameScopes 扫不到 ⇒ canonical 落空 ⇒ 只能走
//    lookupVisibleType ④ 兜底按 m_currentNamespace 逐级拼候选。
//    （BUGS.md B94，docs/learn/83）
// ④ demo：
//      namespace N { std::false_type f; }  ⇒ canonical 从 N 外溯找到 std 限定者
//      namespace std { false_type sf; }    ⇒ std 层短名直接可见
//      namespace N { false_type x; }       ⇒ 拒收（std 层不外溢）
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='BuiltinStdScope.*'
// =============================================================================

#include <gtest/gtest.h>

#include "lexer.h"
#include "name_scope.h"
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

// ── 限定名分类：std 层里真的有 false_type / true_type（Type 位）──
TEST(BuiltinStdScope, QualifiedNamesClassifiedInStdLayer) {
    SemanticAnalyzer sema;
    EXPECT_EQ(sema.classifyParseQualified("std::false_type"), ScopeBit::Type);
    EXPECT_EQ(sema.classifyParseQualified("std::true_type"), ScopeBit::Type);
    // 既有预置不受影响：std::declval 仍是模板位
    EXPECT_NE(sema.classifyParseQualified("std::declval") & ScopeBit::Template, 0u);
}

// ── 短名只在 std 里可见：进入 / 离开 std 与在别的命名空间里均查不到 ──
TEST(BuiltinStdScope, ShortNameVisibleOnlyInsideStd) {
    SemanticAnalyzer sema;
    EXPECT_EQ(sema.classifyParseName("false_type"), 0u);      // 全局：不可见
    sema.openParseScope(ScopeKind::Namespace, "std", ScopeBit::Namespace);
    EXPECT_EQ(sema.classifyParseName("false_type"), ScopeBit::Type);
    EXPECT_EQ(sema.classifyParseName("true_type"), ScopeBit::Type);
    sema.leaveParseScope();
    EXPECT_EQ(sema.classifyParseName("false_type"), 0u);      // 离开 std：不可见

    sema.openParseScope(ScopeKind::Namespace, "N", ScopeBit::Namespace);
    EXPECT_EQ(sema.classifyParseName("false_type"), 0u);      // N 里不可见
    EXPECT_EQ(sema.classifyParseQualified("N::false_type"), 0u);
    sema.leaveParseScope();
}

// ── 别的命名空间里写限定名：走 canonical 命中，不再靠 ④ 外溯拼原样 ──
TEST(BuiltinStdScope, QualifiedNameAcceptedInsideOtherNamespace) {
    auto r = analyze(
        "namespace N {\n"
        "  std::false_type f;\n"
        "  std::true_type t;\n"
        "}\n"
        "int main() { return 0; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "global variable 'N::f' : std::false_type")) << r.log;
    EXPECT_TRUE(has(r.log, "global variable 'N::t' : std::true_type")) << r.log;
    EXPECT_FALSE(has(r.log, "unknown type name")) << r.log;
}

// ── std 内写短名：按 std 层查到（日志形状与既有口径一致）──
TEST(BuiltinStdScope, ShortNameAcceptedInsideStdNamespace) {
    auto r = analyze(
        "namespace std {\n"
        "  false_type sf;\n"
        "  true_type st;\n"
        "}\n"
        "int main() { return 0; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[resolve] 'false_type' 在命名空间 'std' 内 ⇒ std::false_type"))
        << r.log;
    EXPECT_TRUE(has(r.log, "global variable 'std::sf' : std::false_type")) << r.log;
}

// ── 非 std 命名空间里写短名：拒收（std 层不外溢）──
TEST(BuiltinStdScope, ShortNameRejectedOutsideStdNamespace) {
    auto r = analyze(
        "namespace N {\n"
        "  false_type x;\n"
        "}\n"
        "int main() { return 0; }\n");
    ASSERT_TRUE(r.failed);
    EXPECT_TRUE(has(r.message, "unknown type name 'false_type'")) << r.message;
}
