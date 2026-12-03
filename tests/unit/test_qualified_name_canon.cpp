// =============================================================================
// tests/unit/test_qualified_name_canon.cpp —— 限定名口径：源码拼写 vs 登记名
// =============================================================================
// 考察理论点：
//   · [basic.lookup.qual]/1：限定名逐段解析，每一段的上下文是前一段解析出的类。
//     因此 `C` / `B::C` / `A::B::C` 在 A::B::C 的作用域内指**同一个类**：
//     可见名（能写出来的短名）≠ 登记名（本仓类声明表 / 方法表 / 符号表的键）。
//   · [basic.lookup.unqual]/7 + [basic.scope.class]：短名的可见性由作用域链回答
//     （类自身 → 外层类 → 命名空间 → 全局），这条链就是 lookupVisibleType；
//     本批只把它复用为"可见名 → 登记名"的唯一换算点（registeredClassName）。
//   · [expr.ref]/[basic.lookup.classref]：限定调用 `A::f()` = 起点类 + 裸成员名，
//     必须走**类方法表**（按元数选重载），不能查名字表的 `类::成员` 键
//     —— 那里的键被同名不同元数的重载互相覆盖。
//   · [expr.ref]：非静态成员函数必须经由对象调用；类内（或其基类）限定才有隐式 this。
//
// 断言的是【性质】而非拼写：
//   ① 三种限定拼写解析到同一个字段偏移（等价）；
//   ② 限定调用按实参个数选重载（不是"最后一个注册的那个"）；
//   ③ 非静态 + 类外限定 + 无对象 ⇒ 拒收（文案与 clang 逐字相同）；
//   ④ 类内限定调用被改写为 `this->f(...)`（断言 AST 形态）；
//   ⑤ 嵌套类的限定写法的访问检查取【声明类】而不取源码拼写；
//   ⑥ 命名空间限定调用不被误当成类方法；
//   ⑦ 限定调用的起点类来自限定者 —— 绕过派生类隐藏（[class.member.lookup]/8）；
//   ⑧ 类外限定调用只能走限定入口（没有当前类可当起点）。
//
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='QualifiedNameCanon.*'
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

// 跑完整前端，回传生成的汇编文本（语义/语法错误以 std::runtime_error 抛出）。
std::string compileToAsm(const std::string& src) {
    StdoutCapture cap;
    Lexer lexer(src);
    Parser parser(lexer.tokenizeAll());
    auto unit = parser.parseTranslationUnit();
    SemanticAnalyzer sema;
    sema.analyze(unit);
    CodeGen cg;
    return cg.generate(unit, sema.getClassTypes(), sema.getFunctions());
}

std::string compileError(const std::string& src) {
    try {
        compileToAsm(src);
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return {};
}

// 只要日志：把语义阶段的全过程捕获下来（断言换算 / 决议日志行）。
std::string analyzeLog(const std::string& src) {
    StdoutCapture cap;
    Lexer lexer(src);
    Parser parser(lexer.tokenizeAll());
    auto unit = parser.parseTranslationUnit();
    SemanticAnalyzer sema;
    sema.analyze(unit);
    return cap.str();
}

} // namespace

// =============================================================================
// ① 三种限定拼写等价
//    A::B::C 的成员函数里 `C::w` / `B::C::w` / `A::B::C::w` 指同一个字段。
//    ★ 修前 `C::w` 与 `B::C::w` 都报 Undefined variable —— 限定者是源码拼写，
//      拿去比登记名（`A::B::C`）必然不等。
// =============================================================================
TEST(QualifiedNameCanon, ThreeSpellingsResolveToSameField) {
    const std::string log = analyzeLog(R"(
        struct A {
            struct B {
                struct C {
                    int w;
                    C() { w = 5; }
                    int getOwn()  { return C::w; }
                    int getViaB() { return B::C::w; }
                    int getFull() { return A::B::C::w; }
                };
            };
        };
        int main() { A::B::C c; return c.getOwn() + c.getViaB() + c.getFull(); }
    )");
    // 三条 qualified member 日志，偏移都是 0（同一个字段）
    for (const char* spelling : {"'C::w'", "'B::C::w'", "'A::B::C::w'"}) {
        EXPECT_NE(log.find(std::string(spelling) + " → int    (qualified member, offset=0"),
                  std::string::npos)
            << "限定拼写 " << spelling << " 未解析到同一个字段偏移";
    }
}

// =============================================================================
// ② 限定调用按元数选重载
//    `A::sm(5)` 必须选 `sm(int)`。修前名字表 `A::sm` 键被后注册的 `sm()` 覆盖，
//    按元数匹配失败后静默错选 / 报错（B73 的重载面）。
// =============================================================================
TEST(QualifiedNameCanon, QualifiedCallPicksOverloadByArity) {
    const std::string log = analyzeLog(R"(
        struct A {
            static int sm(int x) { return x; }
            static int sm()      { return 2; }
            int g() { return A::sm(5); }
        };
        int main() { A a; return a.g(); }
    )");
    EXPECT_NE(log.find("[call] A.sm(1 args) → int    [class-scoped member call]"),
              std::string::npos)
        << "限定调用应走类方法表并按实参个数选重载";
}

// =============================================================================
// ③ 非静态成员 + 类外限定 + 没有对象 ⇒ 拒收
//    clang++-18: error: call to non-static member function without an object argument
//    ★ 修前静默发射 `A_f`（被调方第一个参数是 this，实参从 %rdi 起 ⇒ 整体错位）。
// =============================================================================
TEST(QualifiedNameCanon, NonStaticQualifiedCallWithoutObjectRejected) {
    const std::string msg = compileError(R"(
        struct A { int f() { return 7; } };
        int main() { return A::f(); }
    )");
    EXPECT_NE(msg.find("call to non-static member function without an object argument"),
              std::string::npos) << msg;
}

// =============================================================================
// ④ 类内限定调用 ⇒ 隐式 this
//    `A::f()` 写在 A 的成员函数里是合法的（[expr.ref]：限定者是当前类或其基类时
//    有隐式 this），必须改写成 `this->f(...)`，否则实参错位（B72 同款）。
// =============================================================================
TEST(QualifiedNameCanon, QualifiedCallInsideClassBindsImplicitThis) {
    StdoutCapture cap;
    Lexer lexer(R"(
        struct A { int f() { return 7; } int g() { return A::f(); } };
        int main() { A a; return a.g(); }
    )");
    Parser parser(lexer.tokenizeAll());
    auto unit = parser.parseTranslationUnit();
    SemanticAnalyzer sema;
    sema.analyze(unit);

    FuncDeclPtr g;
    for (auto& f : sema.getFunctions()) {
        if (f->name == "g" && f->ownerClassName == "A") { g = f; break; }
    }
    ASSERT_NE(g, nullptr) << "应找到 A::g";
    ASSERT_NE(g->body, nullptr);
    ASSERT_FALSE(g->body->statements.empty());

    auto ret = std::static_pointer_cast<ReturnStmt>(g->body->statements.front());
    ASSERT_NE(ret, nullptr);
    ASSERT_NE(ret->value, nullptr);
    ASSERT_EQ(ret->value->kind, NodeKind::Call);

    auto call = std::static_pointer_cast<CallExpr>(ret->value);
    EXPECT_EQ(call->callee->kind, NodeKind::Member)
        << "类内限定调用应改写成 this->f(...)，否则实参错位";
    auto mem = std::static_pointer_cast<MemberExpr>(call->callee);
    EXPECT_EQ(mem->memberName, "f") << "成员名必须是裸名（限定名只用于确定起点类）";
    EXPECT_FALSE(mem->resolvedCalleeSymbol.empty()) << "符号应由 Sema 回填";
}

// =============================================================================
// ⑤ 嵌套类限定写法的访问检查取【声明类】
//    `c.B::C::v` 的限定者是源码拼写 `B::C`，而 private 判据要拿登记名
//    `A::B::C` 去查声明表；换不过去 ⇒ 查不到声明 ⇒ 静默放行。
//    clang++-18: error: 'v' is a private member of 'A::B::C'
// =============================================================================
TEST(QualifiedNameCanon, NestedQualifierAccessUsesDeclarationClass) {
    const std::string msg = compileError(R"(
        struct A {
            struct B {
                struct C {
                    private: int v;
                    public:  C() { v = 1; }
                };
            };
            int use() { B::C c; return c.B::C::v; }
        };
        int main() { A a; return a.use(); }
    )");
    EXPECT_NE(msg.find("'v' is a private member of 'A::B::C'"), std::string::npos) << msg;
}

// =============================================================================
// ⑦ 限定调用绕过派生类隐藏
//    [class.member.lookup]/8：限定名直接指定搜索起点类，不看派生类是否隐藏。
//    `B::f()` 写在 D 的成员函数里必须命中 **B::f**（而不是"当前类 D 的 f"）。
//    ★ 这条同时钉住"限定调用有独立的起点类入口"：若把限定调用降级成类内裸调用
//      （起点 = 当前类 D），日志会变成 `D.f` ⇒ 取到被隐藏的那个。
// =============================================================================
TEST(QualifiedNameCanon, QualifiedCallBypassesDerivedHiding) {
    const std::string log = analyzeLog(R"(
        struct B { int f() { return 10; } };
        struct D : B { int f() { return 20; } int g() { return B::f(); } };
        int main() { D d; return d.g(); }
    )");
    EXPECT_NE(log.find("[call] B.f(0 args) → int    [class-scoped member call]"),
              std::string::npos)
        << "限定调用的起点类应来自限定者 B，不是当前类 D";
    EXPECT_EQ(log.find("[call] D.f(0 args)"), std::string::npos)
        << "不得把限定调用降级成类内裸调用（那会命中被隐藏的 D::f）";
}

// =============================================================================
// ⑧ 类外限定调用：起点类只能来自限定者
//    类外没有 m_currentClassName ⇒ 裸调用入口不适用，限定调用入口是唯一通路。
//    修前名字表的 `A::sm` 键被同名不同元数的重载互相覆盖 ⇒ 选错 / 找不到。
// =============================================================================
TEST(QualifiedNameCanon, QualifiedCallFromOutsideUsesClassTable) {
    const std::string log = analyzeLog(R"(
        struct A {
            static int sm(int x) { return x; }
            static int sm()      { return 2; }
        };
        int main() { return A::sm(5); }
    )");
    EXPECT_NE(log.find("[call] A.sm(1 args) → int    [class-scoped member call]"),
              std::string::npos)
        << "类外限定调用必须走类方法表（按元数选重载）";
}

// =============================================================================
// ⑥ 命名空间限定调用不是类方法
//    `N::f()` 里 N 是命名空间：解析不出类 ⇒ 不进"类 → 方法表"这条入口，
//    仍走普通查找（名字整体保留 `N::f`）。
// =============================================================================
TEST(QualifiedNameCanon, NamespaceQualifiedCallIsNotMemberCall) {
    const std::string log = analyzeLog(R"(
        namespace N { int f() { return 3; } }
        int main() { return N::f(); }
    )");
    EXPECT_NE(log.find("[call] N::f(0 args)"), std::string::npos)
        << "命名空间限定调用应走普通查找，不能被当成类方法";
}
