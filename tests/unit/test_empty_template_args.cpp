// =============================================================================
// tests/unit/test_empty_template_args.cpp —— 空模板实参列表与依赖表达式实参
// =============================================================================
// ① 定位：钉住「模板实参的三处『写了但没人看』」——
//    (a) 空实参列表 `S<>`：Empty ≠ Absent。`templateArgs` 是空 vector 时，
//        [temp.arg.explicit] 的 `S<>` 与裸模板名 `S` 语义相反，判据不能靠
//        vector::empty() 反推；
//    (b) 值实参 / 数组尺寸是【依赖表达式】（`Buf<M + 1>`、`int a[N]`）：
//        替换引擎按 TypePtr 递归，看不见挂在类型节点上的 ExprPtr；
//    (c) 嵌套模板的默认实参引用外层形参（`template<class A = T>`）：
//        外层实例化搬运内层模板时，defaultArg 不随替换表固化 ⇒ A 绑到悬空名。
// ② 源码锚点：
//    clang/lib/Sema/SemaTemplate.cpp:CheckTemplateArgumentList（无条件按形参表
//    补默认实参，不看"有没有写 <>`）；
//    clang/lib/Sema/SemaTemplateInstantiate.cpp:TreeTransform::
//        TransformTemplateParameterList（搬形参表时把默认实参一并 transform）；
//    clang/lib/Sema/TreeTransform.h:TransformType 的 ConstantArrayType 分支
//        （数组尺寸表达式一起 Rebuild）。
//    本实现落在：
//    src/ast/type.h 的 hasExplicitArgs / src/parse/parser.cpp 三处置位 /
//    src/sema/semantic_analyzer.cpp 的 resolveType 判据与 CTAD 判据 /
//    src/sema/template_instantiation.cpp 的 cloneTemplateParams 与
//    substituteType 的 Array、值实参两支。
// ③ 动机：修前三条各自断在不同层，诊断全都不指向根因 ——
//    `S<>` 报「没给模板实参」；`test<int>::test2<>` 报「没有叫 test2 的类型」；
//    `Buf<M+1>` 与 `int a[N]` 报「不是常量表达式」；跨层默认实参被前一条挡住，
//    修好后会静默绑到悬空的形参名上（字段 4 字节变 0 字节）。
// ④ demo（实测，clang++-18 对拍）：
//       S<> s                      ⇒ 默认实参补齐，S_int
//       test<int>::test2<> x       ⇒ 成员类模板路径
//       Buf<M + 1>（M := 3）       ⇒ Buf<4>
//       int a[N]（N := 4）         ⇒ int[4]
//       template<class A = T>      ⇒ 外层 T := int 后 A 固化为 int
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='EmptyTemplateArgs.*:DependentExprArgs.*'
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

// ── `S<>` 走默认实参补齐（[temp.param]/12）────────────────────────────────
// 判据是"写过实参列表"而不是"实参非空"：空表同样进实参处理，先补默认值。
TEST(EmptyTemplateArgs, FillsDefaultArgs) {
    auto r = analyze(
        "template<class A = int> struct S { A v; };\n"
        "void f() { S<> s; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "default argument filled: 'A' := int")) << r.log;
    EXPECT_TRUE(has(r.log, "on-demand instantiation: S<>")) << r.log;
}

// ── 空表不得被当成裸模板名，也不得误入 CTAD ───────────────────────────────
// clang 里 `S<>` 是显式空实参表（[temp.arg.explicit]），CTAD 只对裸名生效。
TEST(EmptyTemplateArgs, NotTreatedAsBareNameOrCtad) {
    auto r = analyze(
        "template<class A = int> struct S { A v; };\n"
        "void f() { S<> s; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_FALSE(has(r.log, "provide template arguments")) << r.log;
    EXPECT_FALSE(has(r.log, "[ctad]")) << r.log;
}

// ── 形参无默认值：诊断要指向"实参太少"，不是"类型不存在"───────────────
TEST(EmptyTemplateArgs, RejectsWhenNoDefault) {
    auto r = analyze(
        "template<class A> struct S { A v; };\n"
        "void f() { S<> s; }\n");
    ASSERT_TRUE(r.failed);
    EXPECT_TRUE(has(r.message, "expects at least 1 argument")) << r.message;
}

// ── 限定名 + 空实参表：`test<int>::test2<>` ──────────────────────────────
// 走的是成员类模板路径（限定者先实例化，再按登记名查蓝图）。
TEST(EmptyTemplateArgs, NestedMemberClassTemplate) {
    auto r = analyze(
        "template<class T>\n"
        "struct test {\n"
        "    template<class A = T>\n"
        "    class test2 { public: A v; };\n"
        "};\n"
        "void f() { test<int>::test2<> x; x.v = 5; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_FALSE(has(r.log, "no type named 'test2'")) << r.log;
    EXPECT_TRUE(has(r.log, "on-demand instantiation: test_int::test2<>")) << r.log;
}

// ── 别名模板的空实参表：`Alias<>` 与类模板 `S<>` 是同一件事 ─────────────
// 别名解糖的个数校验原先是"完全相等"，默认实参补齐只在类模板路径做过。
TEST(EmptyTemplateArgs, AliasTemplateFillsDefault) {
    auto r = analyze(
        "template<class T = int> struct S { T v; };\n"
        "template<class A = double> using Alias = S<A>;\n"
        "void f() { Alias<> a; a.v = 7; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "[alias] ⤷ default argument filled: 'A' := double"))
        << r.log;
    EXPECT_TRUE(has(r.log, "instantiation: S<double>")) << r.log;
}

// ── 值实参是依赖表达式：`Buf<M + 1>` 里的 M 要被替换 ─────────────────────
// 观察点是 cloneExpr 打出的 NTTP 值替换行 —— 值相同（Buf<4>）不能证明替换发生，
// 因为求值期也可能碰巧折出来。
TEST(DependentExprArgs, ValueArgExpressionSubstituted) {
    auto r = analyze(
        "template<int N> struct Buf { int a[4]; };\n"
        "template<int M> struct Holder { Buf<M + 1> b; };\n"
        "void f() { Holder<3> h; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "NTTP value substitution: VarExpr 'M' → IntLiteral 3"))
        << r.log;
    EXPECT_TRUE(has(r.log, "值实参的依赖表达式已替换")) << r.log;
}

// ── 数组尺寸是依赖表达式：`int a[N]` 里的 N 要被替换 ─────────────────────
TEST(DependentExprArgs, ArraySizeExpressionSubstituted) {
    auto r = analyze(
        "template<int N> struct Arr { int a[N]; };\n"
        "void f() { Arr<4> x; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "数组尺寸表达式已替换")) << r.log;
    EXPECT_TRUE(has(r.log, "a : int[4]")) << r.log;
}

// ── 跨层默认实参：外层 T 绑定时把内层的 `A = T` 一起固化 ─────────────────
// 不固化的话，内层实例化拿到的是形参名 T（字段宽度 0），运行期静默算错。
TEST(DependentExprArgs, DefaultArgFrozenAcrossLayers) {
    auto r = analyze(
        "template<class T>\n"
        "struct test {\n"
        "    template<class A = T>\n"
        "    class test2 { public: A v; };\n"
        "};\n"
        "void f() { test<int>::test2<> x; x.v = 5; }\n");
    ASSERT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "default argument of 'A': T → int")) << r.log;
    // 固化成功的判据：内层实例化时 A 被直接替换成 int，而不是 keep as-is。
    EXPECT_TRUE(has(r.log, "TemplateParam 'A' → 'int'")) << r.log;
}
