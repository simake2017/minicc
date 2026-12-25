// =============================================================================
// tests/unit/test_parser_collaborators.cpp —— Parser 协作者统一入口
// =============================================================================
// ① 定位：钉住本轮收口后的三组行为 ——
//    · TemplateArgumentParser::parseDefault 按 TemplateParamKind 分流
//      （Type → type-id，NonType → 统一表达式出口，Template → 模板名）；
//    · TypeIdParser 把数组声明符后缀带入纯类型位置（模板实参、using/typedef、
//      形参表与默认类型实参）；
//    · parseValueArgument 不再用首 Token 白名单，字面量判定看消费后的 AST。
// ② 源码锚点：clang/lib/Parse/ParseTemplate.cpp:ParseTemplateArgument（先
//    isCXXTypeId 再表达式兜底）/ ParseTypeName / ParseDeclarator；本实现落在
//    src/parse/parser.cpp 的 ParseProbe / NameClassifier / LiteralReader /
//    TypeIdParser / TemplateArgumentParser 五个协作者。
// ③ 动机：原来四处手写「首 Token + isExprContinuation 前瞻」与「parseType 试探」，
//    默认实参只按字面量形态猜四支，数组后缀只散落在全局/字段/局部三处。
// ④ demo（clang++-18 对拍）：
//      template<int N = 1 + 2> struct A;            A<> ⇒ N=3
//      template<int M = 3, int N = M + 1> struct A; A<> ⇒ 默认 M=3、N=4
//      template<long L = 4L, auto K = L + 1> struct A; A<> ⇒ K=5（long 形态）
//      template<class T = int[3]> struct A;          A<> ⇒ 字段 int[3]
//      K<true < false> / L<'a' < 'b'>                ⇒ 表达式实参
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

// ── 默认实参：非类型形参走完整表达式出口并折叠 ─────────────────────────────
TEST(TemplateDefaultArgument, NonTypeExpressionEvaluated) {
    auto r = analyze(
        "template<int N = 1 + 2> struct A { int v; };\n"
        "void f() { A<> a; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[fold] (1 + 2) → 3")) << r.log;
    EXPECT_TRUE(has(r.log, "常量表达式实参求值")) << r.log;
    EXPECT_TRUE(has(r.log, "default argument filled: 'N' := 3")) << r.log;
    EXPECT_TRUE(has(r.log, "selecting class template 'A' for <3>")) << r.log;
}

// ── 默认实参可依赖前序值形参：先折叠前一位，再替换后一位表达式 ──────────────
TEST(TemplateDefaultArgument, DependsOnEarlierValueParameter) {
    auto r = analyze(
        "template<int M = 3, int N = M + 1>\n"
        "struct A { int a[N]; };\n"
        "void f() { A<> a; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "default argument filled: 'M' := 3")) << r.log;
    EXPECT_TRUE(has(r.log, "[fold] (3 + 1) → 4")) << r.log;
    EXPECT_TRUE(has(r.log, "default argument filled: 'N' := 4")) << r.log;
    EXPECT_TRUE(has(r.log, "selecting class template 'A' for <3, 4>")) << r.log;
}

// ── auto 值形参：前序实参的形态由 cloneExpr 带进依赖表达式（long 不退回 int）──
TEST(TemplateDefaultArgument, AutoShapePreservedAcrossDependentDefault) {
    auto r = analyze(
        "template<long L = 4L, auto K = L + 1>\n"
        "struct A { int v; };\n"
        "void f() { A<> a; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "default argument filled: 'L' := 4")) << r.log;
    EXPECT_TRUE(has(r.log, "⇒ 5（long）")) << r.log;
    EXPECT_TRUE(has(r.log, "default argument filled: 'K' := 5")) << r.log;
}

// ── bool / char 裸字面量默认值保留形态，不误入类型分支 ───────────────────────
TEST(TemplateDefaultArgument, BoolAndCharLiteralDefaults) {
    auto r = analyze(
        "template<bool B = true> struct A { int v; };\n"
        "template<char C = 'a'> struct B { int v; };\n"
        "void f() { A<> a; B<> b; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "default template argument: 'B' = 1")) << r.log;
    EXPECT_TRUE(has(r.log, "default template argument: 'C' = 97")) << r.log;
    EXPECT_TRUE(has(r.log, "default argument filled: 'B' := 1")) << r.log;
    EXPECT_TRUE(has(r.log, "default argument filled: 'C' := 97")) << r.log;
}

// ── 类型形参默认值：type-id 支持数组后缀 ────────────────────────────────────
TEST(TemplateDefaultArgument, TypeDefaultSupportsArraySuffix) {
    auto r = analyze(
        "template<class T = int[3]> struct A { T v; };\n"
        "void f() { A<> a; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "default template argument: 'T' = int[")) << r.log;
    EXPECT_TRUE(has(r.log, "field: v : int[3]")) << r.log;
}

// ── 类型默认值依赖前序值形参：数组尺寸替换后再布局 ──────────────────────────
TEST(TemplateDefaultArgument, TypeDefaultDependsOnValueParameter) {
    auto r = analyze(
        "template<int N, class T = int[N]>\n"
        "struct A { T a; };\n"
        "void f() { A<3> x; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "default argument 'T' is dependent")) << r.log;
    EXPECT_TRUE(has(r.log, "数组尺寸表达式已替换")) << r.log;
    EXPECT_TRUE(has(r.log, "field: a : int[3]")) << r.log;
}

// ── 别名模板同样支持值默认实参表达式 ────────────────────────────────────────
TEST(TemplateDefaultArgument, AliasTemplateValueDefaultEvaluated) {
    auto r = analyze(
        "template<int N = 1 + 2> using TA = int[N];\n"
        "void f() { TA<> t; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[alias] ⤷ default argument filled: 'N' := 3")) << r.log;
    EXPECT_TRUE(has(r.log, "解糖 ⇒ int[3]")) << r.log;
}

// ── 负例：非类型形参的默认值不能写类型 ──────────────────────────────────────
TEST(TemplateDefaultArgument, NonTypeDefaultRejectsType) {
    auto r = analyze(
        "template<int N = int> struct A { int v; };\n"
        "void f() { A<> a; }\n");
    EXPECT_TRUE(r.failed);
    EXPECT_TRUE(has(r.message, "Unexpected token 'int' in expression")) << r.message;
    EXPECT_FALSE(has(r.message, "default argument filled")) << r.message;
}

// ── 负例：类型形参的默认值不能写值 ──────────────────────────────────────────
TEST(TemplateDefaultArgument, TypeDefaultRejectsValue) {
    auto r = analyze(
        "template<class T = 1> struct A { int v; };\n"
        "void f() { A<> a; }\n");
    EXPECT_TRUE(r.failed);
    EXPECT_TRUE(has(r.message, "Expected type name")) << r.message;
}

// ── 负例：默认值必须是常量表达式 ────────────────────────────────────────────
TEST(TemplateDefaultArgument, NonConstantValueDefaultRejected) {
    auto r = analyze(
        "template<int N = unknown> struct A { int v; };\n"
        "void f() { A<> a; }\n");
    EXPECT_TRUE(r.failed);
    EXPECT_TRUE(has(r.message, "default template argument for parameter 'N' "
                               "is not a constant expression")) << r.message;
}

// ── 负例：默认值必须可窄化到形参类型 ────────────────────────────────────────
TEST(TemplateDefaultArgument, NarrowingValueDefaultRejected) {
    auto r = analyze(
        "template<bool B = 2> struct A { int v; };\n"
        "void f() { A<> a; }\n");
    EXPECT_TRUE(r.failed);
    EXPECT_TRUE(has(r.message, "cannot be narrowed to type 'bool'")) << r.message;
}

// ── 模板实参表达式：比较运算符不再被首 Token 白名单漏掉 ─────────────────────
TEST(TemplateArgumentExpression, ComparisonExpressionsAreParsed) {
    auto r = analyze(
        "template<bool B> struct K { int v; };\n"
        "template<char C> struct L { int v; };\n"
        "void f() {\n"
        "    K<true < false> k;\n"
        "    L<'a' < 'b'> l;\n"
        "}\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "constant expression 'true < false'")) << r.log;
    EXPECT_TRUE(has(r.log, "constant expression 'a < b'")) << r.log;
    EXPECT_TRUE(has(r.log, "[fold] (true < false) → 0")) << r.log;
    EXPECT_TRUE(has(r.log, "[fold] ('a' < 'b') → 1")) << r.log;
}

// ── 裸字面量仍走专用 ofValue 分支（保留旧日志与形态）────────────────────────
TEST(TemplateArgumentExpression, BareLiteralStillUsesSpecializedValuePath) {
    auto r = analyze(
        "template<int N> struct Buf { int v; };\n"
        "void f() { Buf<4> a; Buf<true ? 1 : 2> b; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "integer literal 4 (形态 int)")) << r.log;
    EXPECT_FALSE(has(r.log, "non-type argument (NTTP): constant expression '4'"))
        << r.log;
    EXPECT_TRUE(has(r.log, "constant expression 'true ? 1 : 2'")) << r.log;
}

// ── 字面量形态识别：裸写走 ofValue，带括号退回普通表达式 ────────────────────
TEST(TemplateArgumentExpression, LiteralClassificationKeepsWrittenForm) {
    auto r = analyze(
        "template<long N> struct Buf { int v; };\n"
        "void f() { Buf<-4L> a; Buf<(4)> b; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "negative integer -4 (形态 long)")) << r.log;
    EXPECT_TRUE(has(r.log, "constant expression '( 4 )'")) << r.log;
}

// ── 数组类型进纯类型位置：模板实参、using、typedef、形参声明 ────────────────
TEST(ArrayTypeId, ArraySuffixInTypeIdPositions) {
    auto r = analyze(
        "template<class T> struct Box { T v; };\n"
        "using A = int[3];\n"
        "typedef int B[4];\n"
        "void f(int p[2]) {\n"
        "    Box<int[5]> b;\n"
        "    A a; a[2] = 2;\n"
        "    B c; c[3] = 3;\n"
        "}\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "type alias 'A' = int[3]")) << r.log;
    EXPECT_TRUE(has(r.log, "type alias 'B' = int[4]")) << r.log;
    EXPECT_TRUE(has(r.log, "f(int[2] p) → void")) << r.log;
    EXPECT_TRUE(has(r.log, "field: v : int[5]")) << r.log;
    EXPECT_TRUE(has(r.log, "selecting class template 'Box' for <int[5]>")) << r.log;
}

}  // namespace
