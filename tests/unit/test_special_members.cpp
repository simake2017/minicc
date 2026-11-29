// =============================================================================
// tests/unit/test_special_members.cpp —— 隐式特殊成员：合成、定名、发射（白盒不变量）
// =============================================================================
// 考察理论点：
//   · [class.copy.ctor]/1,5：拷贝构造 X(const X&) 与移动构造 X(X&&) 的**名字相同**
//     （都是本类裸名）、**形参个数相同**（都是 1）—— 唯一区分是首形参的引用种类。
//     推进到符号层就是：同一类里必须有两个【不同】的构造函数符号，而区分依据
//     只能是形参类型链（本项目的 mangling：同名同参数个数 ⇒ 追加类型链）。
//   · [class.copy.assign]/2,4：拷贝赋值与移动赋值更极端 —— 连名字都同为 operator=。
//   · [class.prop]/1：可平凡复制（trivially copyable）⇒ 拷贝初始化可以就地按位
//     复制；不可平凡复制 ⇒ 必须发真实调用。这是本文件全部断言的判据根。
//
// 断言的是【性质】而非拼写：
//   ① Sema 为每个类补齐四个特殊成员，且 specialKind 各就各位（含用户手写的那个）；
//   ② 同一类的拷贝/移动构造拿到【不同】符号（否则链接期两个定义撞成一个）；
//   ③ 不可平凡复制 ⇒ 拷贝初始化的汇编里出现 callq 拷贝构造、没有就地 rep movsb；
//   ④ 可平凡复制 ⇒ 拷贝初始化仍是就地 rep movsb、不调函数（零行为变化）；
//   ⑤ 合成的拷贝构造体自己逐成员展开：类成员 ⇒ callq 成员的拷贝构造，
//      标量成员 ⇒ rep movsb（不能对不平凡成员做位拷贝）；
//   ⑥ 赋值：不可平凡复制 ⇒ callq operator=；平凡 ⇒ 逐字节（无 callq）。
//   ★ ⑦ 合成的拷贝构造【不许把 _vptr 当普通字段复制】—— 多态类的 vptr 由构造函数
//      分支安装，字段复制从偏移 8 起（否则子对象共享父对象的 vptr）。
//
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='SpecialMembers.*'
// =============================================================================

#include <gtest/gtest.h>

#include "codegen.h"
#include "lexer.h"
#include "parser.h"
#include "semantic_analyzer.h"
#include "obs_helpers.h"

#include <string>
#include <vector>

using namespace minicc;

namespace {

struct Pipeline {
    TranslationUnit                         unit;
    std::vector<FuncDeclPtr>                functions;
    std::unordered_map<std::string, TypePtr> classTypes;
    std::string                             semaLog;
    std::string                             asmText;
};

// 编译一段源码，把 Sema 日志与汇编都留下来（各阶段日志用 StdoutCapture 收口）。
Pipeline compile(const std::string& src) {
    Pipeline p;
    StdoutCapture cap;
    Lexer lexer(src);
    auto tokens = lexer.tokenizeAll();
    Parser parser(std::move(tokens));
    p.unit = parser.parseTranslationUnit();
    SemanticAnalyzer sema;
    sema.analyze(p.unit);
    p.functions  = sema.getFunctions();
    p.classTypes = sema.getClassTypes();
    CodeGen cg;
    p.asmText = cg.generate(p.unit, p.classTypes, p.functions);
    p.semaLog = cap.str();
    return p;
}

// 类名 → 该类的某个特殊成员声明（找不到返回 nullptr）。
FuncDeclPtr specialOf(const Pipeline& p, const std::string& cls, SpecialMemberKind kind) {
    for (auto& f : p.functions) {
        if (f && f->ownerClassName == cls && f->specialKind == kind) return f;
    }
    return nullptr;
}

// 符号 → 汇编标签的净化规则（与 CodeGen::asmSymbol 同规则：只留字母数字 _ $）。
// ★ 断言汇编时必须走这一步：`operator=` 里的 '=' 在 .s 里已被换成 '_'，
//   拿 mangledName 原文去匹配永远匹配不上（踩过：以为是"没发调用"，其实是符号形态不同）。
std::string asmName(const std::string& sym) {
    std::string out;
    out.reserve(sym.size());
    for (char c : sym) {
        const bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                       || (c >= '0' && c <= '9') || c == '_' || c == '$';
        out += keep ? c : '_';
    }
    return out;
}

// 一个函数体的汇编片段：从 `<label>:` 起到下一个 `.globl` 止。
std::string bodyOf(const std::string& asmText, const std::string& label) {
    auto strip = [](const std::string& s) {
        auto b = s.find_first_not_of(" \t");
        return b == std::string::npos ? std::string() : s.substr(b);
    };
    std::vector<std::string> lines;
    std::string cur;
    for (char c : asmText) {
        if (c == '\n') { lines.push_back(cur); cur.clear(); }
        else cur.push_back(c);
    }
    if (!cur.empty()) lines.push_back(cur);

    size_t begin = lines.size();
    for (size_t i = 0; i < lines.size(); ++i) {
        if (strip(lines[i]).rfind(label + ":", 0) == 0) { begin = i; break; }
    }
    if (begin == lines.size()) return "";
    std::string body;
    for (size_t i = begin; i < lines.size(); ++i) {
        if (i > begin && strip(lines[i]).rfind(".globl", 0) == 0) break;
        body += lines[i] + "\n";
    }
    return body;
}

} // namespace

// =============================================================================
// ① 四个特殊成员都被合成；用户手写的那个被认出来而不是再合成一个
// =============================================================================
TEST(SpecialMembers, SynthesizedForPlainClass) {
    auto p = compile("struct T { int v; };\nint main() { T a; return 0; }\n");

    ASSERT_NE(specialOf(p, "T", SpecialMemberKind::CopyCtor),   nullptr);
    ASSERT_NE(specialOf(p, "T", SpecialMemberKind::MoveCtor),   nullptr);
    ASSERT_NE(specialOf(p, "T", SpecialMemberKind::CopyAssign), nullptr);
    ASSERT_NE(specialOf(p, "T", SpecialMemberKind::MoveAssign), nullptr);

    // 合成的都带 isDefaulted（用户没写）。
    EXPECT_TRUE(specialOf(p, "T", SpecialMemberKind::CopyCtor)->isDefaulted);
    EXPECT_TRUE(specialOf(p, "T", SpecialMemberKind::MoveAssign)->isDefaulted);

    // 形参形态是判据本身：[class.copy.ctor]/1,5
    EXPECT_TRUE(specialOf(p, "T", SpecialMemberKind::CopyCtor)
                    ->parameters[0].type->isLValueReference());
    EXPECT_TRUE(specialOf(p, "T", SpecialMemberKind::CopyCtor)
                    ->parameters[0].type->referencedType->isConst());
    EXPECT_TRUE(specialOf(p, "T", SpecialMemberKind::MoveCtor)
                    ->parameters[0].type->isRValueReference());

    // 赋值运算符的返回类型是 T&（引用返回 = 返回对象地址）。
    EXPECT_TRUE(specialOf(p, "T", SpecialMemberKind::CopyAssign)
                    ->returnType->isLValueReference());
}

TEST(SpecialMembers, UserCopyCtorRecognizedNotDuplicated) {
    auto p = compile(
        "struct S { int v; S() { v = 1; } S(const S& o) { v = o.v; } };\n"
        "int main() { S a; S b = a; return b.v; }\n");

    auto copy = specialOf(p, "S", SpecialMemberKind::CopyCtor);
    ASSERT_NE(copy, nullptr);
    EXPECT_FALSE(copy->isDefaulted);        // 这是用户写的那个
    EXPECT_NE(copy->body, nullptr);
    EXPECT_FALSE(copy->body->statements.empty());   // 用户写了语句体，不是空壳

    // 移动构造没人写 ⇒ 仍然合成（[class.copy.ctor]/5 与 /1 各自合成，互不影响）
    auto move = specialOf(p, "S", SpecialMemberKind::MoveCtor);
    ASSERT_NE(move, nullptr);
    EXPECT_TRUE(move->isDefaulted);
}

// =============================================================================
// ② 拷贝与移动必须拿到【不同符号】—— 名字相同、参数个数相同，只差类型链
// =============================================================================
TEST(SpecialMembers, CopyAndMoveGetDistinctSymbols) {
    auto p = compile("struct T { int v; };\nint main() { T a; return 0; }\n");

    auto copy = specialOf(p, "T", SpecialMemberKind::CopyCtor);
    auto move = specialOf(p, "T", SpecialMemberKind::MoveCtor);
    ASSERT_NE(copy, nullptr);
    ASSERT_NE(move, nullptr);

    EXPECT_FALSE(copy->mangledName.empty());
    EXPECT_FALSE(move->mangledName.empty());
    EXPECT_NE(copy->mangledName, move->mangledName);   // ★ 撞成一个 ⇒ 链接期两个定义

    // 赋值运算符同理（名字都是 operator=）
    auto ca = specialOf(p, "T", SpecialMemberKind::CopyAssign);
    auto ma = specialOf(p, "T", SpecialMemberKind::MoveAssign);
    ASSERT_NE(ca, nullptr);
    ASSERT_NE(ma, nullptr);
    EXPECT_NE(ca->mangledName, ma->mangledName);
}

// =============================================================================
// ③ 不可平凡复制 ⇒ 拷贝初始化发【真实调用】（旧实现静默逐字节复制）
// =============================================================================
TEST(SpecialMembers, NonTrivialCopyInitCallsCopyCtor) {
    auto p = compile(
        "struct S { int v; S() { v = 1; } S(const S& o) { v = o.v + 100; } };\n"
        "int main() { S a; S b = a; return b.v; }\n");

    auto copy = specialOf(p, "S", SpecialMemberKind::CopyCtor);
    ASSERT_NE(copy, nullptr);

    std::string mainBody = bodyOf(p.asmText, "main");
    ASSERT_FALSE(mainBody.empty());
    EXPECT_NE(mainBody.find("callq " + asmName(copy->mangledName)), std::string::npos)
        << "main 体：\n" << mainBody;
    // 不能退化成就地逐字节复制
    EXPECT_EQ(mainBody.find("trivial copy"), std::string::npos);
}

// =============================================================================
// ④ 可平凡复制 ⇒ 拷贝初始化仍是就地 memcpy，一个 callq 都不发（零行为变化）
// =============================================================================
TEST(SpecialMembers, TrivialCopyInitStaysInline) {
    auto p = compile(
        "struct T { int v; };\n"
        "int main() { T a; T b = a; return b.v; }\n");

    std::string mainBody = bodyOf(p.asmText, "main");
    ASSERT_FALSE(mainBody.empty());
    EXPECT_NE(mainBody.find("trivial copy"), std::string::npos) << "main 体：\n" << mainBody;
    EXPECT_NE(mainBody.find("rep movsb"), std::string::npos);

    // 平凡类的拷贝构造【存在但不被调用】（与 clang 一致：平凡函数不 odr-use 不发射调用）
    auto copy = specialOf(p, "T", SpecialMemberKind::CopyCtor);
    ASSERT_NE(copy, nullptr);
    EXPECT_EQ(mainBody.find("callq " + asmName(copy->mangledName)), std::string::npos);
}

// =============================================================================
// ⑤ 合成的拷贝构造自己逐成员展开：类成员调它的拷贝构造，标量成员 rep movsb
// =============================================================================
TEST(SpecialMembers, SynthesizedCopyRecursesIntoClassMember) {
    auto p = compile(
        "struct M { int v; M() { v = 2; } M(const M& o) { v = o.v + 10; } };\n"
        "struct Outer { M m; int k; };\n"
        "int main() { Outer o; Outer p = o; return p.k; }\n");

    auto outerCopy = specialOf(p, "Outer", SpecialMemberKind::CopyCtor);
    auto memberCopy = specialOf(p, "M", SpecialMemberKind::CopyCtor);
    ASSERT_NE(outerCopy, nullptr);
    ASSERT_NE(memberCopy, nullptr);

    std::string body = bodyOf(p.asmText, asmName(outerCopy->mangledName));
    ASSERT_FALSE(body.empty());
    // 类成员 ⇒ 调用成员的拷贝构造（位拷贝会跳过它的逻辑）
    EXPECT_NE(body.find("callq " + asmName(memberCopy->mangledName)), std::string::npos)
        << "合成的 Outer 拷贝构造体：\n" << body;
    // 标量成员 ⇒ 逐字节复制
    EXPECT_NE(body.find("rep movsb"), std::string::npos);
    // 返回 this（构造约定）
    EXPECT_NE(body.find("返回 this"), std::string::npos);
}

// =============================================================================
// ⑥ 赋值：不可平凡复制 ⇒ callq operator=；可平凡复制 ⇒ 逐字节（无 callq）
// =============================================================================
TEST(SpecialMembers, NonTrivialAssignCallsOperatorAssign) {
    auto p = compile(
        "struct S { int v; S() { v = 1; } S(const S& o) { v = o.v + 100; } };\n"
        "int main() { S a; S b; b = a; return b.v; }\n");

    auto op = specialOf(p, "S", SpecialMemberKind::CopyAssign);
    ASSERT_NE(op, nullptr);

    std::string mainBody = bodyOf(p.asmText, "main");
    ASSERT_FALSE(mainBody.empty());
    EXPECT_NE(mainBody.find("callq " + asmName(op->mangledName)), std::string::npos)
        << "main 体：\n" << mainBody;
    // this 在 rdi（成员函数约定）、源对象地址在 rsi
    EXPECT_NE(mainBody.find("movq %rax, %rdi"), std::string::npos);
    EXPECT_NE(mainBody.find("popq %rsi"), std::string::npos);
}

TEST(SpecialMembers, TrivialAssignStaysInline) {
    auto p = compile(
        "struct T { int v; };\n"
        "int main() { T a; T b; b = a; return b.v; }\n");

    auto op = specialOf(p, "T", SpecialMemberKind::CopyAssign);
    ASSERT_NE(op, nullptr);

    std::string mainBody = bodyOf(p.asmText, "main");
    ASSERT_FALSE(mainBody.empty());
    EXPECT_NE(mainBody.find("class assign"), std::string::npos) << "main 体：\n" << mainBody;
    EXPECT_EQ(mainBody.find("callq " + asmName(op->mangledName)), std::string::npos);
}

// =============================================================================
// ⑦ 合成的拷贝构造不许把 _vptr 当普通字段 —— 多态类字段从偏移 8 起
// =============================================================================
TEST(SpecialMembers, SynthesizedCopySkipsVptr) {
    auto p = compile(
        "struct Shape { int tag; virtual int id() { return 7; } };\n"
        "struct Circle : Shape { int r; int id() override { return 9; } };\n"
        "int main() { Circle c; Circle d = c; return d.id(); }\n");

    auto copy = specialOf(p, "Circle", SpecialMemberKind::CopyCtor);
    ASSERT_NE(copy, nullptr);

    std::string body = bodyOf(p.asmText, asmName(copy->mangledName));
    ASSERT_FALSE(body.empty());
    // 头 8 字节是 _vptr：逐成员复制不能覆盖它（否则会拷进源对象的 vptr —— 对本类
    // 恰好同值，但对"基类子对象拷进派生对象"这类场景就是灾难），所以断言
    // "没有偏移 0 的 rep movsb" 且确实复制了字段（偏移 8/12 的 movsb）。
    EXPECT_EQ(body.find("addq $0, %rdi"), std::string::npos) << body;
    EXPECT_NE(body.find("rep movsb"), std::string::npos) << body;
}
