// =============================================================================
// tests/unit/test_base_class_canon.cpp —— 基类名的口径：源码写法 vs 登记名
// =============================================================================
// 考察理论点：
//   · [class.derived]/1：基类子句里的名字按**类型名**解析，遵循普通作用域查找
//     （类作用域 → 命名空间链 → 全局，[basic.lookup.unqual]/7）。
//   · 本仓的类登记名带作用域（`processClassDecl:1966` 给嵌套类加外层前缀、
//     `processNamespaceDecl:1644` 给命名空间成员加命名空间前缀），而
//     `ClassDecl::baseClassNames` 存的是**源码写法** —— 两者只在"相对写法"下不等：
//       ① 类内相对：`struct Outer { struct D : Inner {}; }`      ⇒ Inner vs Outer::Inner
//       ② 命名空间内裸名：`namespace ns { struct D : B {}; }`     ⇒ B vs ns::B
//       ③ 跨层命名空间裸名：`namespace a { namespace b { struct Y : X {}; } }`
//       ④ 命名空间内带段：`namespace outer { struct D : inner::B {}; }`
//     ⇒ 不换算就一律 `Base class 'X' not found`（合法程序被拒）。
//   · 反方向的边界同样要钉住：类外裸名继承命名空间内的类是**非法**程序
//     （clang: `unknown class name 'B'; did you mean 'ns::B'?`），换算不得把它放行。
//
// 断言的是【性质】：换算后写回 AST 的登记名（`classLayout.bases[0].baseClassName`），
// 而不是日志文案 —— 下游 8 个消费点读的都是这份写回值。
//
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='BaseClassCanon.*'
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

// 跑完整前端；失败时把诊断文案带出来（同 test_member_name_scope 的口径）。
struct Analysis {
    bool        failed = false;
    std::string message;
    std::unordered_map<std::string, ClassDeclPtr> classes;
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
        out.classes = sema.getClassDecls();
    } catch (const std::runtime_error& e) {
        out.failed = true;
        out.message = e.what();
    }
    return out;
}

// 取某类的首个基类子对象名（换算后写回 AST 的登记名）。
std::string firstBaseOf(const Analysis& a, const std::string& className) {
    auto it = a.classes.find(className);
    if (it == a.classes.end() || !it->second->classType) return {};
    const auto& bases = it->second->classType->classLayout.bases;
    return bases.empty() ? std::string() : bases.front().baseClassName;
}

} // namespace

// =============================================================================
// ① 类内相对基类：`Inner` ⇒ `Outer::Inner`
//    修前：Base class 'Inner' not found（clang rc=4）
// =============================================================================
TEST(BaseClassCanon, NestedClassBaseResolvesToRegisteredName) {
    auto a = analyze(R"(
        struct Outer {
            struct Inner { int v; Inner() { v = 4; } };
            struct D : Inner { D() : Inner() {} int g() { return v; } };
        };
        int main() { Outer::D d; return d.g(); }
    )");
    ASSERT_FALSE(a.failed) << a.message;
    EXPECT_EQ(firstBaseOf(a, "Outer::D"), "Outer::Inner");
}

// =============================================================================
// ② 命名空间内裸名：`B` ⇒ `ns::B`
//    修前：Base class 'B' not found（clang rc=5）
// =============================================================================
TEST(BaseClassCanon, NamespaceMemberBaseUsesNamespacePrefix) {
    auto a = analyze(R"(
        namespace ns {
            struct B { int v; B() { v = 5; } };
            struct D : B { D() : B() {} int g() { return v; } };
        }
        int main() { ns::D d; return d.g(); }
    )");
    ASSERT_FALSE(a.failed) << a.message;
    EXPECT_EQ(firstBaseOf(a, "ns::D"), "ns::B");
}

// =============================================================================
// ③ 跨层命名空间裸名：a::b::Y 继承 a::X，写法是 `X`
//    修前：Base class 'X' not found（clang rc=9）
//    ★ 这条钉住 lookupVisibleType 的"命名空间链逐级外溯"，不是只查当前这一层。
// =============================================================================
TEST(BaseClassCanon, EnclosingNamespaceBaseIsFound) {
    auto a = analyze(R"(
        namespace a {
            struct X { int v; X() { v = 9; } };
            namespace b {
                struct Y : X { Y() : X() {} int g() { return v; } };
            }
        }
        int main() { a::b::Y y; return y.g(); }
    )");
    ASSERT_FALSE(a.failed) << a.message;
    EXPECT_EQ(firstBaseOf(a, "a::b::Y"), "a::X");
}

// =============================================================================
// ④ 命名空间内带段相对名：`inner::B` ⇒ `outer::inner::B`
//    修前：Base class 'inner::B' not found（clang rc=7）
//    ★ 这条是 registeredClassName 的边界（首段是命名空间不是类）⇒ 由
//      "当前命名空间前缀"那一步兜住，两步缺一不可。
// =============================================================================
TEST(BaseClassCanon, QualifiedRelativeBaseUsesNamespacePrefix) {
    auto a = analyze(R"(
        namespace outer {
            namespace inner { struct B { int v; B() { v = 7; } }; }
            struct D : inner::B { D() : B() {} int g() { return v; } };
        }
        int main() { outer::D d; return d.g(); }
    )");
    ASSERT_FALSE(a.failed) << a.message;
    EXPECT_EQ(firstBaseOf(a, "outer::D"), "outer::inner::B");
}

// =============================================================================
// ⑤ 类外裸名继承命名空间内的类 ⇒ 仍须拒收（换算不得放行非法程序）
//    clang: unknown class name 'B'; did you mean 'ns::B'?
//    ★ 本实现的文案是既有的 `Base class 'B' not found`（与本批无关的既有口径）。
// =============================================================================
TEST(BaseClassCanon, BareBaseFromOutsideNamespaceStillRejected) {
    auto a = analyze(R"(
        namespace ns { struct B { int v; }; }
        struct D : B { int g() { return v; } };
        int main() { D d; return d.g(); }
    )");
    EXPECT_TRUE(a.failed) << "类外裸名继承命名空间内的类是非法的，不能因换算而放行";
    EXPECT_NE(a.message.find("Base class 'B' not found"), std::string::npos) << a.message;
}

// =============================================================================
// ⑦ 换算失败时诊断必须保留【源码写法】
//    `namespace ns { struct D : NoSuch {}; }` ⇒ 用户写的是 NoSuch，诊断就得说 NoSuch。
//    ★ 这条钉住换算的第三步"查不到就原样返回"：若改成无条件拼出 `ns::NoSuch`
//      返回，诊断会指向一个用户根本没写的名字（换算把根因藏起来了）。
// =============================================================================
TEST(BaseClassCanon, MissingBaseKeepsSourceSpellingInDiagnostic) {
    auto a = analyze(R"(
        namespace ns { struct D : NoSuch { int g() { return 0; } }; }
        int main() { ns::D d; return d.g(); }
    )");
    ASSERT_TRUE(a.failed) << "不存在的基类必须拒收";
    EXPECT_NE(a.message.find("Base class 'NoSuch' not found"), std::string::npos)
        << "诊断应保留源码写法，不能换成换算出来的登记名： " << a.message;
}

// =============================================================================
// ⑥ 已写全的基类名不受影响（口径不变 ⇒ 零漂移的那条路）
// =============================================================================
TEST(BaseClassCanon, FullyQualifiedBaseUnchanged) {
    auto a = analyze(R"(
        namespace ns { struct B { int v; B() { v = 5; } }; }
        struct D : ns::B { D() : B() {} int g() { return v; } };
        int main() { D d; return d.g(); }
    )");
    ASSERT_FALSE(a.failed) << a.message;
    EXPECT_EQ(firstBaseOf(a, "D"), "ns::B");
}
