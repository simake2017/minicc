// =============================================================================
// tests/unit/test_const_fold_literals.cpp —— 布尔/字符字面量参与常量折叠
// =============================================================================
// ① 定位：钉住「常量折叠的输入面」——`true + 1`、`'A' + 1` 与 `4 + 1` 同性质，
//    折叠器必须认这三种字面量，parser 也必须把带运算符的那一支放行到表达式路径。
// ② 源码锚点：clang/lib/AST/ExprConstant.cpp:IntExprEvaluator（各字面量的求值）/
//    clang/lib/AST/Expr.cpp 的 usual arithmetic conversions；本实现落在
//    src/ast/constant_folder.cpp 的 literalValue 与
//    src/parse/parser.cpp 的 parseTemplateArgumentList 的 KwTrue/CharLiteral 两支。
// ③ 动机：修前这两支**各自独立**地断在两层 ——
//    parser 把 `true` 当成整个实参（没有运算符前瞻），后面 `+ 1` 让 expect('>') 失败，
//    整条声明退回比较链，报「未声明标识符」；即便 parser 放行，折叠器只认
//    IntLiteral，Bool/Char 字面量照样折不出来。两道工序缺一不可观测，
//    所以两处必须同批修（TODO.md O 组第 1、2 条）。
// ④ demo（实测，clang++-18 对拍）：
//       K<true + 1>       ⇒ 2
//       K<'A' + 1>        ⇒ 66
//       K<true && false>  ⇒ 0（逻辑运算折成 bool 字面量）
//       K<true ? 7 : 9>   ⇒ 7（三元死分支消除）
//       K<'b' - 'a'>      ⇒ 1
//       反向：`K<true>` / `K<'a'>` 仍是各自的专用分支（日志措辞不变，零漂移）。
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='ConstFoldLiterals.*'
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

// 每个用例共用：Box 带一个整型字段，够实例化、不引入额外语义。
const char* kBox = "template<int N> struct Box { int v; };\n";

bool has(const std::string& log, const std::string& needle) {
    return log.find(needle) != std::string::npos;
}

// ── 布尔字面量参与算术：parser 放行 + 折叠器认节点，两道一起才可观测 ──────
TEST(ConstFoldLiterals, BoolLiteralParticipatesInArithmetic) {
    auto r = analyze(std::string(kBox) + "void f() { Box<true + 1> g; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "constant expression 'true + 1'")) << r.log;
    EXPECT_TRUE(has(r.log, "template arguments OK: Box<2>")) << r.log;
    // 反向：不许再退成「bool literal」那条专用分支。
    EXPECT_FALSE(has(r.log, "NTTP): bool literal")) << r.log;
}

// ── 字符字面量参与算术 ─────────────────────────────────────────────────────
TEST(ConstFoldLiterals, CharLiteralParticipatesInArithmetic) {
    auto r = analyze(std::string(kBox) + "void f() { Box<'A' + 1> g; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    // 日志里的源码片段按 token.text 拼接，字符字面量的 text 不含引号。
    EXPECT_TRUE(has(r.log, "constant expression 'A + 1'")) << r.log;
    EXPECT_TRUE(has(r.log, "template arguments OK: Box<66>")) << r.log;
}

// ── 逻辑运算折成布尔字面量（不是整数）───────────────────────────────────────
TEST(ConstFoldLiterals, LogicalOpFoldsToBoolean) {
    auto r = analyze(std::string(kBox) + "void f() { Box<true && false> g; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "template arguments OK: Box<0>")) << r.log;
}

// ── 三元死分支：条件折成 bool 字面量后整支选边 ─────────────────────────────
TEST(ConstFoldLiterals, ConditionalPicksBranch) {
    auto r = analyze(std::string(kBox) + "void f() { Box<true ? 7 : 9> g; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "template arguments OK: Box<7>")) << r.log;
}

// ── 裸字面量仍走专用分支（零漂移的钉子）────────────────────────────────────
// 判据一旦写成「凡是 bool/char 都进表达式路径」，`Box<true>` 的日志措辞就变了 ——
// 那是几十份基线的漂移，而它本来是对的。
TEST(ConstFoldLiterals, BareLiteralStaysDedicatedBranch) {
    auto r = analyze(std::string(kBox) +
                     "void f() { Box<true> a; Box<'a'> b; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "NTTP): bool literal true")) << r.log;
    EXPECT_TRUE(has(r.log, "NTTP): char literal")) << r.log;
    EXPECT_FALSE(has(r.log, "constant expression 'true'")) << r.log;
}

// ── 折出的字面量必须带上 usual arithmetic conversions 的形态 ────────────────
// `4L + 1` 是 long（不是 int）：auto 形参据此推导出 long，与 `K<5>` 是两个实例
// （[temp.param]/6 形态由实参反推）。折叠器若丢掉 literalType，两者会撞成一个键。
TEST(ConstFoldLiterals, ResultTypeFollowsUsualArithmetic) {
    auto r = analyze("template<auto N> struct K { int v; };\n"
                     "void f() { K<4L + 1> a; K<5> b; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "⇒ 5（long）")) << r.log;
    EXPECT_TRUE(has(r.log, "'N' := long")) << r.log;
    EXPECT_TRUE(has(r.log, "'N' := int")) << r.log;    // K<5> 那一份
}

// ── 纯 int 运算仍折成 int（零漂移的钉子）──────────────────────────────────
TEST(ConstFoldLiterals, IntOperandsStayInt) {
    auto r = analyze("template<auto N> struct K { int v; };\n"
                     "void f() { K<2 + 3> a; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "⇒ 5（int）")) << r.log;
    EXPECT_TRUE(has(r.log, "'N' := int")) << r.log;
}

}  // namespace
