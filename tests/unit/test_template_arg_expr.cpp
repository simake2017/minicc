// =============================================================================
// tests/unit/test_template_arg_expr.cpp —— 模板实参「名字开头」时类型/表达式的分界
// =============================================================================
// ① 定位：钉住 parseTemplateArgumentList 的两条判据 —— 实参以名字开头时，
//    名字表明确登记为纯值名的直接按常量表达式解析；其余（未知名字、类型名、
//    模板名、依赖形参）仍先试 type-id，必须【整条】吃完（停在 ','/'>' 上）才算
//    类型实参，否则回滚按常量表达式重解析。
// ② 源码锚点：clang/lib/Parse/ParseTemplate.cpp:1327 Parser::ParseTemplateArgument
//    （isCXXTypeId(TentativeCXXTypeIdContext::AsTemplateArgument) → 不成再
//    ParseConstantExpressionInExprEvalContext）；本实现落在
//    src/parse/parser.cpp 的 parseTemplateArgumentList 的 else 分支，
//    纯值名短路用 Parser::isValueOnlyName（委托 Sema 活作用域表）。
// ③ 动机：只按「第一个 token 是不是标识符」分流，会把 `Box<a + 1>` 的 `a` 当成
//    类型名吃掉，随后 expect('>') 在上失败 ⇒ 异常冲出模板实参表、被上层
//    「声明 vs 表达式」的试探捕获 ⇒ 整条声明退化成比较链，诊断变成
//    `use of undeclared identifier 'Box'`，完全不提实参。判据放宽成「parseType
//    成功即类型」又会把 `a + 1` 吃掉一半。纯值名短路让已声明变量不再进 type-id
//    试探，其余形态仍靠「试探结束位置」兜底。
// ④ demo（实测，clang++-18 对拍）：
//       const int a = 5;  const int b = 2;
//       Box<a>         ⇒ (value) <constant expression>，Sema 折叠 valueExpr ⇒ 5
//       Box<a + 1>     ⇒ (value) <constant expression> ⇒ 6
//       Box<-a>        ⇒ (value) <constant expression> ⇒ -5
//       Box<a ? b : a> ⇒ (value) <constant expression> ⇒ 2
//       Box<foo()>     ⇒ 交到常量求值，报「不是常量表达式」（值本身另做）
//       交叉印证：Box<a + 1> 与 Box<6> 落到同一个实例（缓存命中），证明两条
//       路径产出的实参等价。
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='TemplateArgExpression.*'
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

// 每个用例共用同一份前缀：Box 只带一个整型字段，够实例化、不引入额外语义。
const char* kBox = "template<int N> struct Box { int v; };\n";

bool has(const std::string& log, const std::string& needle) {
    return log.find(needle) != std::string::npos;
}

// ── 纯值名短路：已声明变量直接按常量表达式实参解析，不再先当类型 ─────────────
// 修前裸名一律先试 type-id ⇒ parser 记 (type) a，再由 Sema 按 NTTP 位重解；
// 修后 parser 用名字表判为纯值名 ⇒ (value) <constant expression>，
// Sema 折叠 valueExpr 得 5。两条路径产出同一个实例 Box<5>。
TEST(TemplateArgExpression, BareValueNameBecomesValueArg) {
    auto r = analyze(std::string(kBox) + "const int a = 5;\nvoid f() { Box<a> g; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "non-type argument (NTTP): constant expression 'a'")) << r.log;
    EXPECT_TRUE(has(r.log, "— (value) <constant expression>")) << r.log;
    EXPECT_TRUE(has(r.log, "⇒ 5")) << r.log;
    EXPECT_TRUE(has(r.log, "template arguments OK: Box<5>")) << r.log;
    EXPECT_FALSE(has(r.log, "— (type) a")) << r.log;
}

// ── 新路径：带运算符的名字表达式必须整体交给表达式解析 ──────────────────────
TEST(TemplateArgExpression, OperatorLedNameBecomesValueArg) {
    auto r = analyze(std::string(kBox) + "const int a = 5;\nvoid f() { Box<a + 1> g; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "non-type argument (NTTP): constant expression 'a + 1'")) << r.log;
    EXPECT_TRUE(has(r.log, "— (value) <constant expression>")) << r.log;
    EXPECT_TRUE(has(r.log, "⇒ 6")) << r.log;
    EXPECT_TRUE(has(r.log, "template arguments OK: Box<6>")) << r.log;
    // 反向：不许再出现「把 a 当类型」的痕迹。
    EXPECT_FALSE(has(r.log, "— (type) a")) << r.log;
}

// ── 试探期的 parseType 日志必须整批消失 ──────────────────────────────────
// `Box<a + 1>` 里 `a` 会被 parseType 吃一次再吐回来。若不回卷日志，读者会在
// 流水里看到一条「base = a (class/tparam)」的幽灵行 —— 那是失败试探的残影。
TEST(TemplateArgExpression, TrialLogsVanishOnRollback) {
    auto r = analyze(std::string(kBox) + "const int a = 5;\nvoid f() { Box<a + 1> g; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_FALSE(has(r.log, "[parse:type] base = a (class/tparam)")) << r.log;
}

// ── 负号 + 名字：不是「负整数字面量」那个特例分支 ──────────────────────────
TEST(TemplateArgExpression, MinusBeforeNameIsExpression) {
    auto r = analyze(std::string(kBox) + "const int a = 5;\nvoid f() { Box<-a> g; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "constant expression '- a'")) << r.log;
    EXPECT_TRUE(has(r.log, "⇒ -5")) << r.log;
}

// ── 函数调用：判定这对（parser 认对了），求值还没跟上（另一批） ─────────────
// 断言的是【诊断指向实参】而不是【求值成功】。修前这里是
// `use of undeclared identifier 'Box'` —— 整条声明退化成比较链的征候。
TEST(TemplateArgExpression, CallArgumentReachesConstantEvaluation) {
    auto r = analyze(std::string(kBox) +
                     "constexpr int foo() { return 3; }\nvoid f() { Box<foo()> g; }\n");
    EXPECT_TRUE(r.failed);
    EXPECT_TRUE(has(r.message, "non-type template argument is not a constant expression"))
        << r.message;
    EXPECT_FALSE(has(r.message, "use of undeclared identifier")) << r.message;
}

// ── 嵌套：内层同样走这条分界，不再冒出「Unexpected token '>'」 ──────────────
TEST(TemplateArgExpression, NestedArgumentDisambiguates) {
    auto r = analyze(std::string(kBox) +
                     "template<class T> struct Vec {};\n"
                     "const int a = 5;\nvoid f() { Vec<Box<a + 1> > g; }\n");
    EXPECT_FALSE(r.failed) << r.message;
}

// ── 两条路径产出等价实参：缓存键相同 ⇒ 只实例化一次 ─────────────────────────
TEST(TemplateArgExpression, TwoSpellingsShareOneInstance) {
    auto r = analyze(std::string(kBox) +
                     "const int a = 5;\nvoid f() { Box<a + 1> g; Box<6> h; }\n");
    EXPECT_FALSE(r.failed) << r.message;
    EXPECT_TRUE(has(r.log, "cache hit")) << r.log;
}

}  // namespace
