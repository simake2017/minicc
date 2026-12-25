// =============================================================================
// tests/unit/test_operator_overload.cpp —— 运算符重载决议（[over.oper]）
// =============================================================================
// ① 定位：钉住 M0 运算符重载的六类语法与决议——成员 operator[] / operator() /
//    operator* / operator++，非成员 operator<，以及用户声明的 operator=。
// ② 源码锚点：clang/lib/Sema/SemaOverload.cpp:AddOperatorCandidates /
//    Sema::BuildOverloadedBinOp（成员候选隐式对象不进实参表，非成员候选含全部
//    操作数，统一按可行性与优劣裁决）；本实现落在
//    src/sema/semantic_analyzer.cpp 的 collect*OperatorCandidates / selectOperatorCandidate。
// ③ 动机：运算符语法节点保持不变，Sema 命中后回填合成 CallExpr（operatorCall），
//    CodeGen 复用普通函数/成员调用通道，避免为每个运算符新增一套代码生成路径。
// ④ demo（clang++-18 对拍）：见 tests/lang/test_basics_71_operator_overload.cpp。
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

// ── 成员 operator[]：下标读取回填合成成员调用 ───────────────────────────────
TEST(OperatorOverload, MemberSubscriptResolved) {
    auto r = analyze(
        "struct V {\n"
        "    int data[2];\n"
        "    int& operator[](int i) { return data[i]; }\n"
        "};\n"
        "int f() { V v; v[0] = 1; return v[0]; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[oper] ★ 成员 V::operator[](1 args) → int&"))
        << r.log;
    EXPECT_TRUE(has(r.log, "(operator[] 重载)")) << r.log;
}

// ── operator[] 优先于既有 at() 约定 ────────────────────────────────────────
TEST(OperatorOverload, SubscriptOverridesAtConvention) {
    auto r = analyze(
        "struct V {\n"
        "    int data[2];\n"
        "    int& at(int i) { return data[i]; }\n"
        "    int& operator[](int i) { return data[i]; }\n"
        "};\n"
        "int f() { V v; return v[0]; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "(operator[] 重载)")) << r.log;
    EXPECT_FALSE(has(r.log, "(sugar for V.at(i))")) << r.log;
}

// ── 成员 operator()：对象调用改写为 operator() 成员调用 ─────────────────────
TEST(OperatorOverload, CallOperatorResolved) {
    auto r = analyze(
        "struct Add {\n"
        "    int operator()(int a, int b) { return a + b; }\n"
        "};\n"
        "int f() { Add add; return add(2, 3); }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[member] Add.operator()() → int")) << r.log;
    EXPECT_TRUE(has(r.log, "[call] Add.operator()(2 args) → int")) << r.log;
}

// ── 成员一元运算符：* 与 ++ 走同一重载通道 ─────────────────────────────────
TEST(OperatorOverload, UnaryOperatorsResolved) {
    auto r = analyze(
        "struct Num {\n"
        "    int v;\n"
        "    int operator*() { return v; }\n"
        "    int operator++() { v = v + 1; return v; }\n"
        "};\n"
        "int f() { Num n; return *n + ++n; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[oper] ★ 成员 Num::operator*(0 args) → int"))
        << r.log;
    EXPECT_TRUE(has(r.log, "[oper] ★ 成员 Num::operator++(0 args) → int"))
        << r.log;
}

// ── 非成员运算符：两侧操作数都进候选实参表 ─────────────────────────────────
TEST(OperatorOverload, NonMemberComparisonResolved) {
    auto r = analyze(
        "struct Vec { int v; };\n"
        "bool operator<(const Vec& a, const Vec& b) { return a.v < b.v; }\n"
        "bool f() { Vec a; Vec b; return a < b; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[oper] ★ 非成员 operator<(2 args) → bool"))
        << r.log;
}

// ── 用户声明 operator= 优先于隐式逐字节赋值/合成特殊成员 ───────────────────
TEST(OperatorOverload, UserAssignOperatorPreferred) {
    auto r = analyze(
        "struct Box {\n"
        "    int v;\n"
        "    Box& operator=(int x) { v = x; return *this; }\n"
        "};\n"
        "void f() { Box b; b = 5; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "用户声明 operator= ⇒ 调用重载 Box_operator=_1_int"))
        << r.log;
}

// ── 运算符名进汇编符号前安全映射：不同运算符不撞同一符号 ───────────────────
TEST(OperatorOverload, OperatorSymbolsAreDistinct) {
    auto r = analyze(
        "struct V {\n"
        "    int v;\n"
        "    int operator+(int x) { return v + x; }\n"
        "    bool operator<(int x) { return v < x; }\n"
        "};\n"
        "int f() { V a; return a + 1 + (a < 2 ? 1 : 0); }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "V_operator_plus_1")) << r.log;
    EXPECT_TRUE(has(r.log, "V_operator_lt_1")) << r.log;
}

// ── 负例：类对象没有可用运算符时拒收，不静默落回内置算术 ───────────────────
TEST(OperatorOverload, MissingOperatorDiagnosed) {
    auto r = analyze(
        "struct V { int v; };\n"
        "int f() { V a; V b; return a + b; }\n");
    ASSERT_TRUE(r.failed);
    EXPECT_TRUE(has(r.message, "invalid operands to binary expression")) << r.message;
}

// ── 负例：operator[] 只能声明为成员函数（[over.oper]/1） ────────────────────
TEST(OperatorOverload, NonMemberSubscriptRejected) {
    auto r = analyze(
        "struct S { int v; };\n"
        "int operator[](S a, int i) { return i; }\n"
        "int f() { return 0; }\n");
    ASSERT_TRUE(r.failed);
    EXPECT_TRUE(has(r.message,
        "overloaded 'operator[]' must be a non-static member function"))
        << r.message;
}

// ── 负例：operator() 实参个数不匹配给出“不可调用”诊断 ──────────────────────
TEST(OperatorOverload, CallOperatorArityMismatchDiagnosed) {
    auto r = analyze(
        "struct S {\n"
        "    int operator()(int x) { return x; }\n"
        "};\n"
        "int f() { S s; return s(1, 2); }\n");
    ASSERT_TRUE(r.failed);
    EXPECT_TRUE(has(r.message,
        "no matching function for call to object of type 'S'"))
        << r.message;
}

// ── 负例：operator[] 返回值类型不能作为赋值目标 ─────────────────────────────
TEST(OperatorOverload, SubscriptValueNotAssignable) {
    auto r = analyze(
        "struct V {\n"
        "    int data[2];\n"
        "    int operator[](int i) { return data[i]; }\n"
        "};\n"
        "int f() { V v; v[0] = 5; return 0; }\n");
    ASSERT_TRUE(r.failed);
    EXPECT_TRUE(has(r.message, "expression is not assignable")) << r.message;
}
