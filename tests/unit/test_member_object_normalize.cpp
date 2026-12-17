// =============================================================================
// tests/unit/test_member_object_normalize.cpp —— 成员访问的对象类型归一（循环版）
// =============================================================================
// ① 定位：钉住 `normalizeObjectType` 的循环语义 —— 剥引用 / 剥 const 可任意多层，
//    指针按 `derefPointer` 只解一层；inferMember 与 inferCall 共用这一份。
// ② 源码锚点：
//    clang/lib/Sema/SemaExprMember.cpp:LookupMemberExpr（按 E1 的表达式类型分派；
//    clang 的表达式类型按 [expr.type]/1 从不带引用，const 随 QualType 一起处理）；
//    本仓 Type 是语法骨架、保留引用与 const 节点，所以需要显式循环归一。
// ③ 动机：单趟固定顺序（箭头 → 引用 → const）在 `const C* const p` 上断掉 ——
//    外层是 Const，箭头那一步看不到指针；等剥出 Pointer(Const(C)) 时已经过了
//    解引用，回头无路 ⇒ 误报 "Cannot access member 'v' on non-class type"。
// ④ demo（实测，clang++-18 对拍）：
//       const C* const p; p->v  ⇒ （修前 non-class type）修后 [member] C.v → int
//       C* const p;       p->v  ⇒ 修后成功
//       const C& r;       r.v   ⇒ 不变（LRef(Const(C)) 两轮剥到 C）
//       C** pp;           pp->v ⇒ 仍报 non-class type 'C*'（指针只解一层）
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='MemberObjectNormalize.*'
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

// ── Const(Pointer(Const(C))) + arrow：const 指针指向 const 对象 ──────────
// 修前单趟顺序看不到外层的 const ⇒ 解引用那步落空；循环两轮 const + 一轮指针。
TEST(MemberObjectNormalize, ConstPointerToConstDeref) {
    auto r = analyze(
        "struct C { int v; };\n"
        "int f(const C* const p) { return p->v; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[member] C.v → int")) << r.log;
}

// ── Const(Pointer(C)) + arrow：const 指针指向非 const 对象 ────────────────
TEST(MemberObjectNormalize, ConstPointerDeref) {
    auto r = analyze(
        "struct C { int v; };\n"
        "int f(C* const p) { return p->v; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[member] C.v → int")) << r.log;
}

// ── 回归钉子：LRef(Const(C)) 的两轮剥法不变 ──────────────────────────────
TEST(MemberObjectNormalize, ConstReferenceStillWorks) {
    auto r = analyze(
        "struct C { int v; };\n"
        "int f(const C& r) { return r.v; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[member] C.v → int")) << r.log;
    EXPECT_FALSE(has(r.log, "non-class")) << r.log;
}

// ── 边界：非类仍报原诊断；指针只解一层（C** 的 p->v 停在 C*）────────────
TEST(MemberObjectNormalize, NonClassStillDiagnosed) {
    auto r1 = analyze(
        "int f(const int x) { return x.v; }\n");
    ASSERT_TRUE(r1.failed);
    EXPECT_TRUE(has(r1.message, "Cannot access member 'v' on non-class type 'int'"))
        << r1.message;

    auto r2 = analyze(
        "struct C { int v; };\n"
        "int f(C** pp) { return pp->v; }\n");
    ASSERT_TRUE(r2.failed);
    EXPECT_TRUE(has(r2.message, "Cannot access member 'v' on non-class type 'C*'"))
        << r2.message;
}
