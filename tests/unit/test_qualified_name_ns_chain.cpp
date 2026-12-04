// =============================================================================
// tests/unit/test_qualified_name_ns_chain.cpp —— 限定者的命名空间链外溯
// =============================================================================
// 考察理论点：
//   · [basic.lookup.unqual]/7：非限定名/相对限定名按「类作用域（含基类）→ 当前
//     命名空间 → 逐级外层命名空间 → 全局」由内向外查找。所以：
//       namespace a { namespace b {
//           struct C {};            // 登记名 a::b::C
//           struct D : b::C {};     // b 是 a 的成员 ⇒ b::C 就是 a::b::C（合法）
//       } }
//     这个写法 clang 接受，而"只拼当前命名空间整串"的换算会试出 a::b::b::C（不存在）
//     ⇒ 必须【逐级外溯】。这是 B75 第②步（m_currentNamespace + spelled）的边界。
//   · 同一个洞在表达式域还有第二张脸：outer 内的 `inner::Q::sv`，静态成员的扁平键
//     是 `outer::inner::Q::sv`，而源码只写了相对前三段。
//   · 反方向：补全必须"查到了才用"。`NoSuch::Q::sv` 三档都不中 ⇒ 原样，
//     诊断要说用户写的名字（不允许硬拼出 outer::NoSuch::Q::sv 之类的幻影）。
//
// 断言的是【性质】：① 写回 AST 的基类登记名；② 静态成员解析出的键（日志里的
// `限定名 'X' ⇒ 登记名 'Y'`）；③ 失败时的诊断文案。
//
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='QualifiedNameNsChain.*'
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

struct Analysis {
    bool        failed = false;
    std::string message;
    std::string log;          // 全阶段日志（判据看其中的 [resolve] 行）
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
    out.log = cap.str();
    return out;
}

std::string firstBaseOf(const Analysis& a, const std::string& className) {
    auto it = a.classes.find(className);
    if (it == a.classes.end() || !it->second->classType) return {};
    const auto& bases = it->second->classType->classLayout.bases;
    return bases.empty() ? std::string() : bases.front().baseClassName;
}

} // namespace

// =============================================================================
// ① 嵌套命名空间内用【本层名字】限定：a::b 里写 `b::C` ⇒ a::b::C
//    修前：Base class 'b::C' not found（clang rc=8）
//    ★ 这条钉住"逐级外溯"里【a 那一档】：只拼当前整串会得到 a::b::b::C。
// =============================================================================
TEST(QualifiedNameNsChain, NestedNamespaceSelfNameBase) {
    auto a = analyze(R"(
        namespace a { namespace b {
            struct C { int v; C() { v = 8; } };
            struct D : b::C { D() : C() {} int g() { return v; } };
        } }
        int main() { a::b::D d; return d.g(); }
    )");
    ASSERT_FALSE(a.failed) << a.message;
    EXPECT_EQ(firstBaseOf(a, "a::b::D"), "a::b::C");
}

// =============================================================================
// ② 表达式域的同一张脸：outer 内写 `inner::Q::sv`
//    修前：Undefined variable 'inner::Q::sv'（clang rc=25）
//    ★ 静态成员的扁平键是登记名拼出来的，源码只写相对段 ⇒ inferVar 的符号表
//      那一步要按换算结果再查一次，并把 expr.name 回填成登记键（CodeGen 靠它取符号）。
// =============================================================================
TEST(QualifiedNameNsChain, StaticMemberViaRelativeNamespacePath) {
    auto a = analyze(R"(
        namespace outer {
            namespace inner { struct Q { static int sv; int v; Q() { v = 3; } }; }
            int inner::Q::sv = 11;
            struct D { int g() { return inner::Q::sv; } };
        }
        int main() { outer::D d; return d.g(); }
    )");
    ASSERT_FALSE(a.failed) << a.message;
    EXPECT_NE(a.log.find("'inner::Q::sv' ⇒ 登记名 'outer::inner::Q::sv'"), std::string::npos)
        << "相对写法应换算成扁平键的登记名：\n" << a.log;
}

// =============================================================================
// ③ 写全的写法原样（零漂移那条路）：Step 1 按原拼写一次命中，不该有换算日志
// =============================================================================
TEST(QualifiedNameNsChain, FullyQualifiedStaticMemberNeedsNoConversion) {
    auto a = analyze(R"(
        namespace outer {
            namespace inner { struct Q { static int sv; }; }
            int inner::Q::sv = 11;
            struct D { int g() { return outer::inner::Q::sv; } };
        }
        int main() { outer::D d; return d.g(); }
    )");
    ASSERT_FALSE(a.failed) << a.message;
    EXPECT_EQ(a.log.find("'outer::inner::Q::sv' ⇒ 登记名"), std::string::npos)
        << "写全的名字不该走换算：\n" << a.log;
}

// =============================================================================
// ④ 类的【对象成员】同样走换算：`inner::Q q; q.v` 里的类型名是相对写法
//    （类型名查找与限定者查找共用同一份可见性规则，这里钉住声明侧没被弄坏）
// =============================================================================
TEST(QualifiedNameNsChain, RelativeTypeNameInDeclaration) {
    auto a = analyze(R"(
        namespace outer {
            namespace inner { struct Q { int v; Q() { v = 4; } }; }
            struct D { int g() { inner::Q q; return q.v; } };
        }
        int main() { outer::D d; return d.g(); }
    )");
    ASSERT_FALSE(a.failed) << a.message;
}

// =============================================================================
// ⑤ 反方向：换算补不出名字时不得硬拼 —— `NoSuch::Q::sv` 仍报错，且诊断说原拼写
// =============================================================================
TEST(QualifiedNameNsChain, MissingNameKeepsSourceSpelling) {
    auto a = analyze(R"(
        namespace outer { struct D { int g() { return NoSuch::Q::sv; } }; }
        int main() { outer::D d; return d.g(); }
    )");
    ASSERT_TRUE(a.failed) << "不可见的限定名必须拒收";
    EXPECT_NE(a.message.find("NoSuch::Q::sv"), std::string::npos)
        << "诊断应保留源码拼写，不能换成换算/补全出来的名字： " << a.message;
}

// =============================================================================
// ⑥ 基类域的反方向同样钉住：命名空间里的相对基类名补不出 ⇒ 仍报 not found，
//    且文案是用户写的 `b::NoSuch`（不是 a::b::NoSuch 之类的补全值）
// =============================================================================
TEST(QualifiedNameNsChain, MissingRelativeBaseKeepsSourceSpelling) {
    auto a = analyze(R"(
        namespace a { namespace b { struct D : b::NoSuch { int g() { return 0; } }; } }
        int main() { a::b::D d; return d.g(); }
    )");
    ASSERT_TRUE(a.failed) << "不存在的基类必须拒收";
    EXPECT_NE(a.message.find("Base class 'b::NoSuch' not found"), std::string::npos)
        << a.message;
}
