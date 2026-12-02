// =============================================================================
// tests/unit/test_access_control.cpp —— 访问控制：判据单点与三条放行规则
// =============================================================================
// 考察理论点：
//   · [class.access]/1：类成员对【同一个类的成员】可见，public 对谁都能看；
//     `class` 的默认访问级别是 private，`struct` 是 public（[class.access]/1 末段）。
//   · [class.protected]/1：派生类的成员可以访问基类的 protected 成员。
//   · [class.access.nest]/1（C++11 起）：嵌套类对其 enclosing 类的成员享有同等访问权。
//   · ★ 判据落点：访问控制是【使用点】的判据，**不是**定义登记的判据 ——
//     clang 的 SemaAccess::CheckAccess 由使用点（取成员处）调用，成员挂进
//     DeclContext 时从不看 access。本文件第 ⑧ 例钉住这条：
//     private 成员照样进布局、照样有全局符号，只是取不到。
//
// 断言的是【性质】而非拼写：
//   ① 类外取 private 字段 ⇒ 拒收，文案与 clang 逐字相同；
//   ② 同类内取 private ⇒ 放行（否则每个类都编不过自己）；
//   ③ public ⇒ 谁都能看，struct 的默认级别就是 public；
//   ④ private **static 数据成员**：`A::s` 与 `a.s` 是同一个成员的两种写法，
//      必须过同一条判据（两条路径在源码里相距 1000 行，容易只堵一条）；
//   ⑤ private **static 成员函数**：`A::sm()` 走的是函数表扁平键那条路，
//      连 inferMember 都不经过，也不能漏；
//   ⑥ protected：派生类放行、类外拒收；
//   ⑦ 嵌套类访问外层 private ⇒ 放行（用「登记名前缀」判，不看 decl 树）；
//   ⑧ 定义登记不看 access：private 字段仍在 classLayout.fields 里、private
//      static 仍在全局符号表里 —— 可见性与存在性是两件事。
//
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='AccessControl.*'
// =============================================================================

#include <gtest/gtest.h>

#include "codegen.h"
#include "lexer.h"
#include "parser.h"
#include "semantic_analyzer.h"
#include "obs_helpers.h"

#include <string>
#include <unordered_map>

using namespace minicc;

namespace {

struct Pipeline {
    TranslationUnit                          unit;
    std::vector<FuncDeclPtr>                 functions;
    std::unordered_map<std::string, TypePtr> classTypes;
};

// 跑完整前端（Lexer→Parser→Sema→CodeGen），把最终状态交回来。
// 语义错误以 std::runtime_error 抛出（SemanticAnalyzer::error）。
Pipeline compile(const std::string& src) {
    Pipeline p;
    StdoutCapture cap;
    Lexer lexer(src);
    Parser parser(lexer.tokenizeAll());
    p.unit = parser.parseTranslationUnit();
    SemanticAnalyzer sema;
    sema.analyze(p.unit);
    p.functions  = sema.getFunctions();
    p.classTypes = sema.getClassTypes();
    CodeGen cg;
    cg.generate(p.unit, p.classTypes, p.functions);
    return p;
}

// 期望拒收：回传错误文案（不拒收则回传空串 —— 断言会当场变红）。
std::string accessError(const std::string& src) {
    try {
        compile(src);
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return {};
}

} // namespace

// =============================================================================
// ① 类外取 private 字段 ⇒ 拒收，且文案与 clang 逐字相同
//    clang++-18: error: 'v' is a private member of 'A'
// =============================================================================
TEST(AccessControl, PrivateFieldFromOutsideRejected) {
    const std::string msg = accessError(R"(
        class A { int v; public: A() { v = 1; } };
        int main() { A a; return a.v; }
    )");
    EXPECT_NE(msg.find("'v' is a private member of 'A'"), std::string::npos) << msg;
}

// =============================================================================
// ② 同一个类的成员访问本类 private ⇒ 放行
//    ★ 若这条也拦，每个类的成员函数都编不过自己 —— 判据立刻变成"不可用"。
// =============================================================================
TEST(AccessControl, MemberFunctionSeesOwnPrivate) {
    const std::string msg = accessError(R"(
        class A { int v; public: A() { v = 1; } int g() { return v; } };
        int main() { A a; return a.g(); }
    )");
    EXPECT_EQ(msg, "") << msg;
}

// =============================================================================
// ②' 同类内**经 this** 取自己的 private ⇒ 放行
//     ★ 与 ② 是两条不同的路：裸名 `v` 走 inferVar 的名字查找（作用域链天然只到本类），
//       而 `this->v` 走 inferMember 的**成员访问**路径、要过判据。
//       缺了这一例，"删掉同类放行规则"这种突变在单测侧不可观测（实测 m2 漏网）。
// =============================================================================
TEST(AccessControl, ThisAccessToOwnPrivateAllowed) {
    const std::string msg = accessError(R"(
        class A { int v; public: A() { v = 1; } int g() { return this->v; } };
        int main() { A a; return a.g(); }
    )");
    EXPECT_EQ(msg, "") << msg;
}

// =============================================================================
// ③ public 谁都能看；struct 的默认访问级别就是 public
//    判据不能"见 class 就拦、见 struct 就放" —— 它只看声明上记的 access。
// =============================================================================
TEST(AccessControl, StructDefaultIsPublicAndPublicAlwaysVisible) {
    EXPECT_EQ(accessError(R"(
        struct S { int v; };
        int main() { S s; s.v = 3; return s.v; }
    )"), "");

    EXPECT_EQ(accessError(R"(
        class A { public: int v; A() { v = 0; } };
        int main() { A a; return a.v; }
    )"), "");
}

// =============================================================================
// ④ private static 数据成员：`A::s` 与 `a.s` 同一条判据
//    ★ 两条路径在源码里相距很远（inferVar 的扁平符号键 / inferMember 的成员查找），
//      只堵一条就会出现"换个写法就绕过去"。
// =============================================================================
TEST(AccessControl, PrivateStaticDataMemberRejectedBothSpellings) {
    const std::string msg1 = accessError(R"(
        class A { static int s; public: static int init() { return 1; } };
        int A::s = 5;
        int main() { return A::s; }
    )");
    EXPECT_NE(msg1.find("'s' is a private member of 'A'"), std::string::npos) << msg1;

    const std::string msg2 = accessError(R"(
        class A { static int s; public: static int init() { return 1; } };
        int A::s = 5;
        int main() { A a; return a.s; }
    )");
    EXPECT_NE(msg2.find("'s' is a private member of 'A'"), std::string::npos) << msg2;
}

// =============================================================================
// ⑤ private static 成员函数：`A::sm()` 走函数表（m_functionMap 的扁平键），
//    连 inferMember 都不经过 ⇒ 判据得在"选定声明之后"再落一次。
// =============================================================================
TEST(AccessControl, PrivateStaticMethodCallRejected) {
    const std::string msg = accessError(R"(
        class A { static int sm() { return 1; } public: static int ok() { return 2; } };
        int main() { return A::sm(); }
    )");
    EXPECT_NE(msg.find("'sm' is a private member of 'A'"), std::string::npos) << msg;
}

// =============================================================================
// ⑥ protected：派生类的成员放行，类外拒收
//    ★ 放行靠派生关系（isClassOrBaseOf），不是靠"名字里有什么"。
// =============================================================================
TEST(AccessControl, ProtectedInDerivedAllowedOutsideRejected) {
    // 放行半用【protected 成员函数】而不是数据成员：基类字段的**读取**另有一个
    // 已知缺陷（合成默认构造不调基类构造 ⇒ 读到 0，BUGS.md B68），
    // 与本判据无关 —— 别让它把访问控制的用例染红。
    EXPECT_EQ(accessError(R"(
        struct B { protected: int pf() { return 5; } };
        struct D : B { int use() { return this->pf(); } };
        int main() { D d; return d.use(); }
    )"), "");

    const std::string msg = accessError(R"(
        struct B { protected: int p; };
        int main() { B b; return b.p; }
    )");
    EXPECT_NE(msg.find("'p' is a protected member of 'B'"), std::string::npos) << msg;
}

// =============================================================================
// ⑦ 嵌套类访问 enclosing 类的 private ⇒ 放行
//    判据：使用方登记名以「声明类::」为前缀（Outer::Inner）。
// =============================================================================
TEST(AccessControl, NestedClassSeesEnclosingPrivate) {
    // 用引用形参（`p->field` 是既有缺口 B50 同族，与本判据无关）
    EXPECT_EQ(accessError(R"(
        class Outer {
            int secret;
        public:
            void setv() { secret = 7; }
            struct Inner {
                int peek(Outer& o) { return o.secret; }   // 嵌套类对 enclosing 的 private
            };
        };
        int main() { return 0; }
    )"), "");
}

// =============================================================================
// ⑦' 模板实例里的 private 也拦：access 必须随声明一起**克隆**
//     ★ 漏掉这步的话，`Box<int>` 的成员全都退回 public（克隆体没带 access）
//       —— 合法程序不受影响、非法程序静默通过，是典型的新缺口。
//       诊断里的类名是**实例名** `Box_int`（全项目统一的改名口径，见 learn/13、learn/49）。
// =============================================================================
TEST(AccessControl, TemplateInstanceKeepsMemberAccess) {
    const std::string msg = accessError(R"(
        template <class T> class Box {
            T v;
            int priv() { return 1; }
        public:
            Box() { v = 0; }
            int pub() { return 2; }
        };
        int main() { Box<int> b; return b.priv(); }
    )");
    EXPECT_NE(msg.find("'priv' is a private member of 'Box_int'"), std::string::npos) << msg;
}

// =============================================================================
// ⑧ ★ 定义登记不看 access：private 成员照样进布局、照样有全局符号
//    这条钉住的是"判据落在使用点"—— 若哪天有人把 access 塞进定义登记，
//    布局或符号表会先缺一块，这个用例当场变红。
// =============================================================================
TEST(AccessControl, VisibilityIsJudgedAtUseSiteNotAtDefinition) {
    const std::string src = R"(
        class A { int v; static int s; public: A() { v = 1; } int g() { return v; } };
        int A::s = 5;
        int main() { A a; return a.g(); }
    )";
    StdoutCapture cap;
    Lexer lexer(src);
    Parser parser(lexer.tokenizeAll());
    auto unit = parser.parseTranslationUnit();
    SemanticAnalyzer sema;
    sema.analyze(unit);          // 全程序合法：private 成员只在类内被用到

    auto types = sema.getClassTypes();
    auto it = types.find("A");
    ASSERT_NE(it, types.end());
    // ① private 字段照样占布局（存在性与可见性无关）
    EXPECT_EQ(it->second->classLayout.fields.size(), 1u);
    EXPECT_EQ(it->second->classLayout.fields.front().name, "v");
    EXPECT_EQ(it->second->classLayout.fields.front().access, AccessModifier::Private);

    // ② private static 照样有全局符号（定义登记不看 access）
    ASSERT_NE(sema.getSymbolTable().lookup("A::s"), nullptr);
}
