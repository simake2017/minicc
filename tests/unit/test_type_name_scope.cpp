// =============================================================================
// tests/unit/test_type_name_scope.cpp —— 类型名解析收口到作用域表（声明语境起点）
// =============================================================================
// ① 定位：钉住 resolveType / lookupVisibleType 的名字换算语义 ——
//    名字先在 ParseScopeTable 里按【声明所在位置的登记路径】换算成登记名，
//    再查类型表 / 符号表；类模板实例化路径不再因 m_currentNamespace 为空而落空。
// ② 源码锚点：
//    clang/lib/Sema/SemaLookup.cpp:LookupUnqualified / LookupQualifiedName
//    （沿 DeclContext 链查找；上下文由声明自身携带，不是运行期全局状态）；
//    本仓 src/sema/parse_scope.cpp:canonical（层链外溯 + 后续段不外溢）。
// ③ 动机：模板实例化在 main（全局）里按需触发时 m_currentNamespace 为空，
//    而注册名是全限定名（N::C / Outer::Inner / N::D）—— 短名直查必落空
//    （BUGS.md B90，docs/learn/80）。
// ④ demo（实测，clang++-18 对拍）：
//       namespace N { struct C{}; template<class T> struct D { C c; }; }
//       N::D<int> d;  ⇒ field: c : N::C（修前 unknown type name 'C'）
//       Outer { struct Inner{}; template<class T> struct Box { Inner i; }; }
//       ⇒ field: i : Outer::Inner
//       命名空间内短名模板 id：struct E { D<int> d; }; ⇒ 实例化成功
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='TypeNameScope.*'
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

// ── 命名空间类模板的字段短名（q1）：实例化起点 N::D_int 层链外溯到 N:: ──
TEST(TypeNameScope, NamespaceTemplateFieldShortName) {
    auto r = analyze(
        "namespace N { struct C { int v; };\n"
        "template<class T> struct D { C c; }; }\n"
        "int main() { N::D<int> d; return 0; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "field: c : N::C")) << r.log;
}

// ── 嵌套命名空间类模板的字段短名（r4）：A::B::D_int 外溯到 A::B:: ──
TEST(TypeNameScope, NestedNamespaceTemplateFieldShortName) {
    auto r = analyze(
        "namespace A { namespace B {\n"
        "struct C { int v; };\n"
        "template<class T> struct D { C c; };\n"
        "} }\n"
        "int main() { A::B::D<int> d; return 0; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "field: c : A::B::C")) << r.log;
}

// ── 外层类的嵌套类型被嵌套类模板引用（r1）：Outer::Box_int 外溯到 Outer:: ──
TEST(TypeNameScope, NestedClassTemplateOuterShortName) {
    auto r = analyze(
        "struct Outer {\n"
        "  struct Inner { int v; };\n"
        "  template<class T> struct Box { Inner i; };\n"
        "};\n"
        "int main() { Outer::Box<int> b; return 0; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "field: i : Outer::Inner")) << r.log;
}

// ── 模板方法体内的短名（r2）：实例方法分析时语境仍是 N::D_int ──
TEST(TypeNameScope, TemplateMethodBodyShortName) {
    auto r = analyze(
        "namespace N {\n"
        "struct C { int v; };\n"
        "template<class T> struct D { int f() { C c; c.v = 3; return c.v; } };\n"
        "}\n"
        "int main() { N::D<int> d; return d.f(); }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[member] N::C.v → int")) << r.log;
}

// ── 命名空间内短名模板 id（s2）：D<int> 先换算成 N::D 再查蓝图表 ──
TEST(TypeNameScope, NamespaceTemplateShortNameId) {
    auto r = analyze(
        "namespace N {\n"
        "struct C { int v; };\n"
        "template<class T> struct D { C c; };\n"
        "struct E { D<int> d; };\n"
        "}\n"
        "int main() { N::E e; return 0; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "field: d : N::D_int")) << r.log;
}

// ── 模板实例里的嵌套类短名（e2）：实例化时补登 N::D_int:: 作用域 ──
TEST(TypeNameScope, TemplateInstanceNestedClassShortName) {
    auto r = analyze(
        "namespace N {\n"
        "template<class T> struct D { struct E { int x; }; E e; };\n"
        "}\n"
        "int main() { N::D<int> d; d.e.x = 7; return d.e.x; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "field: e : N::D_int::E")) << r.log;
}

// ── 模板实例里的类内别名短名（e3）：别名随实例补登进类作用域 ──
TEST(TypeNameScope, TemplateInstanceClassAliasShortName) {
    auto r = analyze(
        "namespace N {\n"
        "struct C { int v; };\n"
        "template<class T> struct D { using X = C; X c; };\n"
        "}\n"
        "int main() { N::D<int> d; return 0; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "field: c : N::C")) << r.log;
}

// ── 回归：写全的 N::C 仍走同一路，且不产生额外换算日志 ──
TEST(TypeNameScope, FullyQualifiedStillWorks) {
    auto r = analyze(
        "namespace N {\n"
        "struct C { int v; };\n"
        "template<class T> struct D { N::C c; };\n"
        "}\n"
        "int main() { N::D<int> d; return 0; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "field: c : N::C")) << r.log;
}

// ── 负例：表里不存在、符号表也查不到 ⇒ 仍报 unknown type name ──
TEST(TypeNameScope, UnknownNameStillRejected) {
    auto r = analyze(
        "namespace N { template<class T> struct D { NoSuch x; }; }\n"
        "int main() { N::D<int> d; return 0; }\n");
    ASSERT_TRUE(r.failed);
    EXPECT_TRUE(has(r.message, "unknown type name 'NoSuch'")) << r.message;
}
