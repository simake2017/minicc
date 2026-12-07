// =============================================================================
// tests/unit/test_canonical_scope_source.cpp —— 限定名换算的答案来源
// =============================================================================
// 考察理论点：
//   · [basic.lookup.qual]/1：限定名的首段可以是【命名空间】也可以是类，
//     后面各段只在前一段落到的那层里找 —— 两种限定者走同一条规则。
//   · [basic.lookup.unqual]/7：首段按「当前类 → 逐级外层命名空间 → 全局」由内向外。
//   · 判据单点：相对写法 → 登记名 的答案只有一个来源（ParseScopeTable::canonical），
//     表达式域（变量 / 调用）与继承域共用它；本文件钉的是表达式域。
//
// 本批（B79）扶正的是【答案从哪来】：早先由 `m_currentNamespace + "::" + 拼写`
// 猜，只能猜中"类"和"静态成员"两种形态，命名空间限定的【自由函数】和
// 【全局变量】一直靠 inferCall / inferVar 里各自的兜底扫描才勉强能过。
// 现在表里既有命名空间也有类，一条规则通吃 —— 日志里能看见同一种换算行。
//
// 断言的是【性质】：① 限定名的限定者换成登记名（日志里的 `[call]` / `[resolve]` 行）；
//   ② 起点是【当前类】（类内方法里写相对限定名，靠外溯找到命名空间那一档）。
//
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='CanonicalScopeSource.*'
// =============================================================================

#include <gtest/gtest.h>

#include "codegen.h"
#include "lexer.h"
#include "obs_helpers.h"
#include "parser.h"
#include "semantic_analyzer.h"

#include <string>

using namespace minicc;

namespace {

struct Analysis {
    bool        failed = false;
    std::string message;
    std::string log;          // 全阶段日志（判据看其中的换算行）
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
    } catch (const std::runtime_error& e) {
        out.failed = true;
        out.message = e.what();
    }
    out.log = cap.str();
    return out;
}

} // namespace

// =============================================================================
// ① 命名空间限定的【自由函数】：outer 内写 `inner::helper()`
//    ★ 第一条判据：限定者 inner 不是类，而是命名空间 —— 同一条换算规则照样答得出
//      `outer::inner::helper`（修前靠 inferCall 里另一条兜底扫描才过）。
// =============================================================================
TEST(CanonicalScopeSource, NamespaceQualifiedFreeFunctionResolves) {
    auto a = analyze(R"(
        namespace outer {
            namespace inner { int helper() { return 4; } }
            int use() { return inner::helper(); }
        }
        int main() { return outer::use(); }
    )");
    ASSERT_FALSE(a.failed) << a.message;
    EXPECT_NE(a.log.find("限定名 'inner::helper' ⇒ 登记名 'outer::inner::helper'"),
              std::string::npos)
        << "命名空间限定的自由函数应换算成登记名：\n" << a.log;
}

// =============================================================================
// ② 命名空间限定的【全局变量】：outer 内写 `inner::gv`
//    ★ 表达式域那张脸：符号表的键是 `outer::inner::gv`，源码只写了相对两段。
// =============================================================================
TEST(CanonicalScopeSource, NamespaceQualifiedGlobalVariableResolves) {
    auto a = analyze(R"(
        namespace outer {
            namespace inner { int gv = 5; }
            int use() { return inner::gv; }
        }
        int main() { return outer::use(); }
    )");
    ASSERT_FALSE(a.failed) << a.message;
    EXPECT_NE(a.log.find("限定名 'inner::gv' ⇒ 登记名 'outer::inner::gv'"), std::string::npos)
        << "命名空间限定的全局变量应换算成登记名：\n" << a.log;
}

// =============================================================================
// ③ 起点是【当前类】：类内方法里写相对限定名，要靠类 → 外层命名空间的外溯
//    ★ 起点层是 `outer::D::`（类），答案却在 `outer::`（命名空间）那一层 ——
//      这条钉住"起点 = 当前类"以及"逐级外溯"，而不是"只拼当前命名空间整串"。
// =============================================================================
TEST(CanonicalScopeSource, CallFromClassMethodUsesClassAsStart) {
    auto a = analyze(R"(
        namespace outer {
            namespace inner { int helper() { return 6; } }
            struct D { int g() { return inner::helper(); } };
        }
        int main() { return outer::D().g(); }
    )");
    ASSERT_FALSE(a.failed) << a.message;
    EXPECT_NE(a.log.find("限定名 'inner::helper' ⇒ 登记名 'outer::inner::helper'"),
              std::string::npos)
        << "类内方法的起点层应为 outer::D::，逐级外溯到 outer::：\n" << a.log;
}
