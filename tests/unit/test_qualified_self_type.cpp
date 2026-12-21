// =============================================================================
// tests/unit/test_qualified_self_type.cpp —— 类内用【限定拼写】引用自身类
// =============================================================================
// ① 定位：钉住 lookupVisibleType 的「自身类」判据 —— 只要名字表换算出的登记名
//    等于当前类（registered == cls），`name` 是裸名（`B`）还是限定拼写
//    （`A::B` / `Outer::Inner`）都指向同一个类型本体。
// ② 源码锚点：
//    [class.ctor]/[class.name] 的 injected-class-name（clang 的
//      Sema::LookupInjectedClassNameType / Parser 把类名先入作用域再进类体）；
//    本仓 src/sema/semantic_analyzer.cpp:lookupVisibleType（② 类作用域链分类）。
// ③ 动机：类类型登记（m_classTypes / 符号表）在本类字段解析【之后】，
//    类内引用自身只能靠 ② 的 self 捷径。B90 给 self 判据加了「裸名」要求，
//    限定拼写 `A::B` 被挡掉 ⇒ 命名空间内报 unknown type name、
//    嵌套类走限定名分支 resolveType 无限递归（BUGS.md B91，docs/learn/81）。
// ④ demo（实测，clang++-18 对拍）：
//       namespace A { struct B { A::B* self; }; }       ⇒ field: self : A::B*
//       struct A { struct B { A::B* p; }; };            ⇒ field: p : A::B*
//       限定拼写不打 [sema:self]（日志口径同 B90 的 `N::InnerS`，逐字零漂移）
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='QualifiedSelfType.*'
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

// ── 命名空间内：字段用限定拼写引用自身类（修前 unknown type name 'A::B'）──
TEST(QualifiedSelfType, NamespaceQualifiedSelfField) {
    auto r = analyze(
        "namespace A { struct B { A::B* self; int v; }; }\n"
        "int main() { A::B b; b.v = 5; return b.v; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "field: self : A::B*")) << r.log;
    // 限定拼写不打 [sema:self]（日志口径与裸名区分，保住 B90 的零漂移）
    EXPECT_FALSE(has(r.log, "[sema:self] A::B")) << r.log;
}

// ── 嵌套类：字段用限定拼写引用自身类（修前 resolveType 无限递归爆栈）──
TEST(QualifiedSelfType, NestedQualifiedSelfField) {
    auto r = analyze(
        "struct A { struct B { A::B* p; }; };\n"
        "int main() { A::B b; return 0; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "field: p : A::B*")) << r.log;
}

// ── 方法体内局部声明用限定拼写引用自身类 ──
TEST(QualifiedSelfType, QualifiedSelfInMethodBody) {
    auto r = analyze(
        "namespace A { struct B { int v; int f() { A::B tmp; tmp.v = 3; return tmp.v; } }; }\n"
        "int main() { A::B b; return b.f(); }\n");
    ASSERT_FALSE(r.failed) << r.message;
}

// ── 三层嵌套：相对限定拼写 `Outer::Deep::Leaf` 命中登记名 `Outer::Deep::Leaf` ──
TEST(QualifiedSelfType, TripleNestedQualifiedSelfField) {
    auto r = analyze(
        "struct Outer { struct Deep { struct Leaf { Outer::Deep::Leaf* self; }; }; };\n"
        "int main() { Outer::Deep::Leaf l; return 0; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "field: self : Outer::Deep::Leaf*")) << r.log;
}

// ── 回归：裸名自身类仍走 [sema:self] 日志分支（B90 口径不变）──
TEST(QualifiedSelfType, BareSelfStillLogsSelf) {
    auto r = analyze(
        "namespace A { struct B { B* bare; }; }\n"
        "int main() { A::B b; return 0; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[sema:self] B 在类 'A::B' 作用域内")) << r.log;
}

// ── 负例：限定者存在、成员不存在仍拒收（诊断指向根因，不因放宽判据放行）──
TEST(QualifiedSelfType, UnknownQualifiedMemberRejected) {
    auto r = analyze(
        "struct A { struct B { A::NoSuch* p; }; };\n"
        "int main() { return 0; }\n");
    ASSERT_TRUE(r.failed);
    EXPECT_TRUE(has(r.message, "no type named 'NoSuch' in 'A'")) << r.message;
}
