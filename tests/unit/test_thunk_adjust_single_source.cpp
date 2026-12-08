// =============================================================================
// tests/unit/test_thunk_adjust_single_source.cpp —— 多继承 this 调整量的单一来源
// =============================================================================
// 考察理论点：
//   · Itanium C++ ABI §2.4：**非虚**继承的 non-virtual thunk 就是
//     `this += 固定偏移; jmp 真实函数` —— 调整量是**编译期常量**（子对象偏移静态可知）。
//   · 本仓这个常量的唯一计算点在 Sema：直接次基类的
//       BaseSubobject::offsetToTop = -(子对象偏移)（[relocate] 阶段），
//     随后由 injectVTableAndRTTI 抄进 VTableSegment::offsetToTop 并填进槽位（learn/73）
//     三个消费点都读它：① 次表头的 offset-to-top 槽 ② thunk 的 `addq $常量, %rdi`
//     ③ thunk 标签名（`D_g_thunk16`）。谁都不许再写一遍 `-(int)base.offset`，
//     否则就是"同一判据两份实现"，两边一旦分叉，就出现"标签说 16、实际加 -24"
//     这类**没有任何测试看得见**的静默错位（BUGS.md B78 / docs/learn/70）。
//   · 早先的实现读 `vptr[-2]` 在运行期取调整量，形参 thunkAdjust 只进注释 ——
//     契约是"装饰"而不是"承重"，这正是本单测要钉住的形态。
//
// 断言的是【性质】而非具体文本：
//   ① thunk 体里**没有** `vptr` 读取，用的是立即数加法
//   ② 立即数的值 == 次表头 offset-to-top 的值（同源，不可能各自漂移）
//   ③ 标签名里的数字 == |调整量|
//
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='ThunkAdjust.*'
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

struct Emitted {
    bool        failed = false;
    std::string message;
    std::string asmText;
};

// 走完整前端 + CodeGen，把汇编文本取出来（不做链接）。
Emitted emit(const std::string& src) {
    Emitted out;
    StdoutCapture cap;
    try {
        Lexer lexer(src);
        Parser parser(lexer.tokenizeAll());
        auto unit = parser.parseTranslationUnit();
        SemanticAnalyzer sema;
        sema.analyze(unit);
        CodeGen codegen;
        out.asmText = codegen.generate(unit, sema.getClassTypes(), sema.getFunctions());
    } catch (const std::runtime_error& e) {
        out.failed = true;
        out.message = e.what();
    }
    return out;
}

// 取从 from 起、到含 to 的那一行为止的片段（找不到返回空串）。
std::string sliceUntil(const std::string& text, const std::string& from,
                       const std::string& to) {
    const auto b = text.find(from);
    if (b == std::string::npos) return {};
    const auto e = text.find(to, b);
    if (e == std::string::npos) return {};
    return text.substr(b, e - b + to.size());
}

// A/B 各带一个虚函数、D 双继承并覆写两者 ⇒ 次表 B 段需要一个 thunk。
const char* kMIProgram = R"(
    struct A { int x; A() { x = 1; } virtual int f() { return 10; } };
    struct B { int y; B() { y = 2; } virtual int g() { return 20; } };
    struct D : A, B { D() : A(), B() {} int f() { return 100; } int g() { return 200; } };
    int main() { D d; A* pa = &d; B* pb = &d; return pa->f() + pb->g(); }
)";

} // namespace

// =============================================================================
// ① thunk 用立即数（编译期常量），不读 vptr —— ABI §2.4 的 non-virtual thunk
// =============================================================================
TEST(ThunkAdjust, ThunkUsesImmediateNotVptrRead) {
    auto e = emit(kMIProgram);
    ASSERT_FALSE(e.failed) << e.message;
    const std::string thunk = sliceUntil(e.asmText, "_thunk16:", "jmp");
    ASSERT_FALSE(thunk.empty()) << "没有发射 thunk：\n" << e.asmText;
    EXPECT_NE(thunk.find("addq  $-16, %rdi"), std::string::npos)
        << "thunk 应把常量直接加到 this：\n" << thunk;
    EXPECT_EQ(thunk.find("(%rax") , std::string::npos)
        << "thunk 不该再从 vptr 里读调整量：\n" << thunk;
}

// =============================================================================
// ② 次表头的 offset-to-top 与 thunk 的立即数同源（同一个 VTableSegment 回填值）
//    ★ 这条是本批的正题：把".quad"那份自己算的 -(int)offset 换成 offsetToTop 之后，
//      两处只能一起对、一起错 —— 不允许一个对一个错。
// =============================================================================
TEST(ThunkAdjust, SecondaryHeaderMatchesThunkImmediate) {
    auto e = emit(kMIProgram);
    ASSERT_FALSE(e.failed) << e.message;
    // 次表段头：注释里带 secondary vtable 的那一段之后第一条 .quad
    const std::string seg = sliceUntil(e.asmText, "secondary vtable for 'B'", "RTTI");
    ASSERT_FALSE(seg.empty()) << "没有发射次表段：\n" << e.asmText;
    EXPECT_NE(seg.find(".quad -16"), std::string::npos)
        << "次表 offset-to-top 应等于 -(子对象偏移)：\n" << seg;
    const std::string thunk = sliceUntil(e.asmText, "_thunk16:", "jmp");
    EXPECT_NE(thunk.find("addq  $-16, %rdi"), std::string::npos)
        << "两处必须同源：\n" << thunk;
}

// =============================================================================
// ③ 子对象偏移为 0 的主基类：offsetToTop 恒 0（不调整）
//    A 是主基类 ⇒ 主表段头 `offset-to-top = 0`，且 A 的方法调用不经 thunk。
// =============================================================================
TEST(ThunkAdjust, PrimarySegmentHeaderIsZero) {
    auto e = emit(kMIProgram);
    ASSERT_FALSE(e.failed) << e.message;
    const std::string head = sliceUntil(e.asmText, "_ZTV1D:", "RTTI");
    ASSERT_FALSE(head.empty()) << e.asmText;
    EXPECT_NE(head.find(".quad 0"), std::string::npos) << head;
}

// =============================================================================
// ④ 没有次基类时不发射 thunk（单继承不该多出跳板）
// =============================================================================
TEST(ThunkAdjust, SingleInheritanceEmitsNoThunk) {
    auto e = emit(R"(
        struct A { int x; A() { x = 1; } virtual int f() { return 10; } };
        struct D : A { int f() { return 100; } };
        int main() { D d; A* pa = &d; return pa->f(); }
    )");
    ASSERT_FALSE(e.failed) << e.message;
    EXPECT_EQ(e.asmText.find("_thunk"), std::string::npos)
        << "单继承不应有 thunk：\n" << e.asmText;
}
