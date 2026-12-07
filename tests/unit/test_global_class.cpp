// =============================================================================
// 定位：全局类对象的完整存储与地址表示；考察 [basic.stc.static]、[dcl.ref]。
// 源码锚点：clang/lib/CodeGen/CodeGenModule.cpp:6364:EmitGlobalVarDefinition；
//   clang/lib/CodeGen/CGExpr.cpp:3620:EmitDeclRefLValue。
// 动机：只验证退出码会漏掉相邻空白掩盖的越界，尺寸与取址必须分别断言。
// demo：S{int a,b,c;} 的 g 使用完整布局；标量 n 仍加载值。
//   S pick() 复制对象；S& pick() 不复制；运行侧由集成 60/61/62 对拍 clang。
// =============================================================================
#include <gtest/gtest.h>
#include "codegen.h"
#include "lexer.h"
#include "parser.h"
#include "semantic_analyzer.h"
#include "obs_helpers.h"
#include <string>

using namespace minicc;

namespace {
std::string compileGlobal(const std::string& source) {
    StdoutCapture capture;
    Lexer lexer(source);
    Parser parser(lexer.tokenizeAll());
    auto unit = parser.parseTranslationUnit();
    SemanticAnalyzer sema;
    sema.analyze(unit);
    CodeGen codegen;
    return codegen.generate(unit, sema.getClassTypes(), sema.getFunctions());
}

std::string pickBody(const std::string& assembly) {
    const auto begin = assembly.find("    pick:");
    if (begin == std::string::npos) return {};
    return assembly.substr(begin, assembly.find(".globl", begin) - begin);
}
}

TEST(GlobalClass, StorageUsesCompleteLayout) {
    StdoutCapture capture;
    Lexer lexer("struct S { int a; int b; int c; }; S g; int main(){return 0;}");
    Parser parser(lexer.tokenizeAll());
    auto unit = parser.parseTranslationUnit();
    SemanticAnalyzer sema;
    sema.analyze(unit);
    const auto size = sema.getClassTypes().at("S")->classLayout.totalSize;
    ASSERT_GT(size, 8u);
    CodeGen codegen;
    const auto assembly = codegen.generate(unit, sema.getClassTypes(), sema.getFunctions());
    const auto label = assembly.find("g: ");
    ASSERT_NE(label, std::string::npos);
    const auto storage = assembly.substr(label, assembly.find("\n\n", label) - label);
    EXPECT_NE(storage.find(".zero " + std::to_string(size)), std::string::npos);
    EXPECT_EQ(storage.find(".quad 0"), std::string::npos);
}

TEST(GlobalClass, ExpressionProducesAddressNotFirstWord) {
    const auto assembly = compileGlobal(
        "struct S { int v; }; S g; int main(){g.v=11;return g.v;}");
    EXPECT_NE(assembly.find("leaq g(%rip), %rax"), std::string::npos);
    EXPECT_EQ(assembly.find("movq g(%rip), %rax"), std::string::npos);
}

TEST(GlobalClass, ValueReturnCopiesFromGlobalAddress) {
    const auto assembly = compileGlobal(
        "struct S{int a;int b;int c;}; S g; S pick(){return g;} int main(){return 0;}");
    const auto body = pickBody(assembly);
    ASSERT_FALSE(body.empty());
    EXPECT_NE(body.find("leaq g(%rip), %rax"), std::string::npos);
    EXPECT_NE(body.find("rep movsb"), std::string::npos);
}

TEST(GlobalClass, ReferenceReturnDoesNotCopy) {
    const auto assembly = compileGlobal(
        "struct S{int a;int b;int c;}; S g; S& pick(){return g;} int main(){return 0;}");
    const auto body = pickBody(assembly);
    ASSERT_FALSE(body.empty());
    EXPECT_NE(body.find("leaq g(%rip), %rax"), std::string::npos);
    EXPECT_EQ(body.find("movq g(%rip), %rax"), std::string::npos);
    EXPECT_EQ(body.find("rep movsb"), std::string::npos);
}

TEST(GlobalClass, ScalarAndPointerStillLoadValues) {
    const auto assembly = compileGlobal(
        "struct S{int v;}; S* p; int n=7; int main(){return n+p->v;}");
    EXPECT_NE(assembly.find("movq n(%rip), %rax"), std::string::npos);
    EXPECT_NE(assembly.find("movq p(%rip), %rax"), std::string::npos);
    EXPECT_EQ(assembly.find("leaq p(%rip), %rax"), std::string::npos);
}

TEST(GlobalClass, NamespaceAndConstUseRegisteredLayout) {
    const auto assembly = compileGlobal(
        "namespace N{struct S{int a;int b;int c;}; const S g;}"
        "int main(){return N::g.c;}");
    EXPECT_NE(assembly.find("leaq N__g(%rip), %rax"), std::string::npos);
    EXPECT_EQ(assembly.find("movq N__g(%rip), %rax"), std::string::npos);
}
