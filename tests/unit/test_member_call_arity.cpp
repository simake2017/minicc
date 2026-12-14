// =============================================================================
// tests/unit/test_member_call_arity.cpp —— 成员调用的两条判据：对象类型归一 + 实参个数
// =============================================================================
// ① 定位：钉住 inferCall 成员调用主路的两个前置判据 ——
//    (a) 对象类型要按 [expr.ref] 归一（剥指针 / 剥引用 / 剥 const）才认得出"这是类"；
//    (b) 成员查找要按调用点实参个数筛（[over.match.funcs] 可行性第一步），
//        否则"有同名方法"会被当成"能这样调用"。
// ② 源码锚点：
//    clang/lib/Sema/SemaExprMember.cpp:LookupMemberExpr（对象类型先归一）；
//    clang/lib/Sema/SemaOverload.cpp:isFunctionUsable / BuildOverloadCandidateSet
//        （候选可行性第一步 = 形参个数匹配）；
//    clang/lib/Sema/SemaTemplateDeduction.cpp: 替换失败落 SFINAE。
//    本实现落在 src/sema/semantic_analyzer.cpp:inferCall 的 memberCallClass 推导
//    与 src/sema/semantic_analyzer.cpp:inferMember 的 methodArity。
// ③ 动机：两条判据各缺一半时，探测型 decltype 会答错 ——
//    `declval<T>()` 给 `T&&`（不是 class）⇒ 主路判据落空，掉进无择优的兜底；
//    `int begin(int)` 在零实参探测里被当成"有 begin" ⇒ is_range<T> 假阳性。
// ④ demo（实测，clang++-18 对拍）：
//       Container{begin(), end()}     ⇒ 主路 [class-scoped member call] 两行
//       OnlyInt{begin(int), end()}    ⇒ No member 'begin' ⇒ SFINAE 软失败
//       Base{virtual f(), f(int)}     ⇒ b.f(2) 的 [member] 选 f(int)（无 virtual 标记）
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='MemberCallArgs.*'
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
    } catch (const std::runtime_error& e) {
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

// ── 引用对象走主路：`declval<T>()` 给的是 `T&&`，归一后才能进类作用域判决 ──
// 观测点是主路独有的日志行：修前三行（declval / member / callee type）合不成一行。
TEST(MemberCallArgs, ReferenceObjectUsesMainPath) {
    auto r = analyze(
        "struct Container { int begin() { return 1; } int end() { return 2; } };\n"
        "template<class T, class = void> struct is_range : public std::false_type {};\n"
        "template<class T>\n"
        "struct is_range<T, std::void_t<decltype(std::declval<T>().begin()),\n"
        "                               decltype(std::declval<T>().end())>>\n"
        "    : public std::true_type {};\n"
        "void f() { bool b = is_range<Container>::value; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[call] Container.begin(0 args) → int    "
                           "[class-scoped member call]")) << r.log;
}

// ── 零实参探测不得匹配带参方法：元数不符 ⇒ 直接上下文里软失败 ──────────────
// 修前 `int begin(int)` 被当成"有 begin"，is_range<OnlyInt> 假阳性（clang 判 false）。
TEST(MemberCallArgs, ZeroArgProbeRejectsExtraParam) {
    auto r = analyze(
        "struct OnlyInt { int begin(int x) { return x; } int end() { return 2; } };\n"
        "template<class T, class = void> struct is_range : public std::false_type {};\n"
        "template<class T>\n"
        "struct is_range<T, std::void_t<decltype(std::declval<T>().begin()),\n"
        "                               decltype(std::declval<T>().end())>>\n"
        "    : public std::true_type {};\n"
        "void f() { bool b = is_range<OnlyInt>::value; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "No member 'begin' in class 'OnlyInt'")) << r.log;
    EXPECT_TRUE(has(r.log, "可被吸收为软失败")) << r.log;
}

// ── 字段访问不带实参，元数判据必须保持"不筛"（-1）────────────────────────
// 回归钉子：把 -1 也换成 0 会让 `s.begin` 这种字段名在"零参方法筛选"里落空。
TEST(MemberCallArgs, FieldAccessKeepsArity) {
    auto r = analyze(
        "struct S { int begin; int end; };\n"
        "void f() { S s; s.begin = 3; int x = s.begin + s.end; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_FALSE(has(r.log, "[class-scoped member call]")) << r.log;
    EXPECT_FALSE(has(r.log, "No member 'begin'")) << r.log;
}

// ── 重载按元数选：`b.f(2)` 必须落到 `f(int)`，不是先注册的 `f()` ───────────
// 修前 inference 层按裸名首命中 ⇒ 日志把 f() 的 virtual 标记打在了 f(2) 上。
TEST(MemberCallArgs, OverloadPickedByArity) {
    auto r = analyze(
        "struct Base { virtual int f() { return 1; } int f(int x) { return x; } };\n"
        "void f() { Base b; int v = b.f(2); }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[member] Base.f() → int    (method)")) << r.log;
    EXPECT_FALSE(has(r.log, "(method, virtual)")) << r.log;
    EXPECT_TRUE(has(r.log, "[call] Base.f(1 args) → int")) << r.log;
}
