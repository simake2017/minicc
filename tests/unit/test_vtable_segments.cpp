// =============================================================================
// 定位：vtable 的段集合 = 主表段 + 所有多态基类各自的次表段（含继承来的）。
// 源码锚点：clang/lib/AST/VTableBuilder.cpp:1442（主表占槽规则）与
//   VTableBuilder::AddVTable（递归为每个多态基类建段）。
// 动机：三个病灶一个结构前提 —— 次表段曾挂在「直接基类子对象」上，只能表达
//   一层多继承；主表是否新增槽又另由一条 bool 判定，两者一旦不同步就静默错答。
//   BUGS.md B80/B81/B82。
// demo：D : A, B 覆写 B::g ⇒ 主表多一格（指向 D::g），B 段多一个 thunk；
//   E : D 再覆写 ⇒ 主表那格原地改写、B 段整段继承，段头 offset-to-top = -8。
// 断言的是结构不变量，不是日志文本：
//   ① 覆写次基类 ⇒ 主表新增一格且 thunkAdjust 为 0（主表槽不调整 this）
//   ② 次表段那格 isOverridden 且 thunkAdjust == -(段偏移)
//   ③ 段随继承搬进派生类：owner 是直接基类，offset = owner 偏移 + 段在 owner 内偏移
//   ④ 再覆写只改句柄，不新增主表槽（否则静态/动态两张表槽序漂移）
//   ⑤ 空派生类的 totalSize 容得下所有基类子对象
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

// 走完 Sema，把类表取出来（不生成汇编）。
std::shared_ptr<SemanticAnalyzer> analyze(const std::string& source) {
    StdoutCapture capture;
    Lexer lexer(source);
    Parser parser(lexer.tokenizeAll());
    auto unit = parser.parseTranslationUnit();
    auto sema = std::make_shared<SemanticAnalyzer>();
    sema->analyze(unit);
    return sema;
}

const VTableSegment* findSegment(const ClassLayout& layout, const std::string& base) {
    for (auto& seg : layout.vtableSegments)
        if (seg.baseClassName == base) return &seg;
    return nullptr;
}

// 主表里名字为 name 的槽（找不到返回 nullptr）。主表 = 段集合的首段（N4）。
const VTableEntry* findPrimarySlot(const ClassLayout& layout, const std::string& name) {
    const VTableSegment* primary = layout.primarySegment();
    if (!primary) return nullptr;
    for (auto& entry : primary->entries)
        if (entry.baseFunctionName == name) return &entry;
    return nullptr;
}

const char* kTwoBases = R"(
    struct A { virtual int f() { return 10; } };
    struct B { virtual int g() { return 20; } };
    struct D : A, B { int g() { return 200; } };
    struct E : D { int g() { return 231; } };
    int main() { E e; D* pd = &e; return pd->g(); }
)";

} // namespace

// =============================================================================
// ① 覆写次基类 ⇒ 主表新增一格（Itanium 的例外只覆盖主基类，BUGS.md B80）
// =============================================================================
TEST(VTableSegments, SecondaryOverrideTakesPrimarySlot) {
    auto sema = analyze(kTwoBases);
    auto& layout = sema->getClassTypes().at("D")->classLayout;

    const VTableEntry* slot = findPrimarySlot(layout, "g");
    ASSERT_NE(slot, nullptr) << "覆写次基类的 g 必须在主表占一格";
    EXPECT_TRUE(slot->isOverridden);       // 它确实是一条覆写
    EXPECT_EQ(slot->thunkAdjust, 0);       // 但主表槽直接填本类实现，不经 thunk
    ASSERT_TRUE(slot->method != nullptr);
    EXPECT_EQ(slot->method->name, "g");

    // 次表段那格才是需要 thunk 的
    const VTableSegment* seg = findSegment(layout, "B");
    ASSERT_NE(seg, nullptr);
    ASSERT_EQ(seg->entries.size(), 1u);
    EXPECT_TRUE(seg->entries[0].isOverridden);
    EXPECT_EQ(seg->entries[0].thunkAdjust, -8);   // B 子对象在 D 里偏移 8
}

// =============================================================================
// ② 次表段的 offset-to-top 与 thunk 立即数同源（同一个 [inject] 计算结果）
// =============================================================================
TEST(VTableSegments, SegmentOffsetToTopMatchesThunk) {
    auto sema = analyze(kTwoBases);
    auto& layout = sema->getClassTypes().at("D")->classLayout;
    const VTableSegment* seg = findSegment(layout, "B");
    ASSERT_NE(seg, nullptr);
    EXPECT_EQ(seg->offset, 8u);
    EXPECT_EQ(seg->offsetToTop, -static_cast<int>(seg->offset));
    for (auto& entry : seg->entries)
        if (entry.isOverridden)
            EXPECT_EQ(entry.thunkAdjust, seg->offsetToTop)
                << "thunk 调整量必须等于段头的 offset-to-top";
}

// =============================================================================
// ③ 段随继承搬进派生类的 _ZTV（BUGS.md B81）
// =============================================================================
TEST(VTableSegments, SegmentInheritedThroughDerivation) {
    auto sema = analyze(kTwoBases);
    auto& eLayout = sema->getClassTypes().at("E")->classLayout;

    const VTableSegment* seg = findSegment(eLayout, "B");
    ASSERT_NE(seg, nullptr) << "E 的 _ZTV 必须带上 B 段";
    EXPECT_EQ(seg->ownerBaseName, "D");   // 段是随直接基类 D 继承来的
    EXPECT_EQ(seg->offset, 8u);           // B 子对象在 E 里同样偏移 8
    EXPECT_EQ(seg->offsetToTop, -8);
    ASSERT_EQ(seg->entries.size(), 1u);
    EXPECT_EQ(seg->entries[0].thunkAdjust, -8);
}

// =============================================================================
// ④ 再派生一层覆写：原地改写，不新增主表槽（槽序必须两端一致）
// =============================================================================
TEST(VTableSegments, OverrideInDerivedKeepsSlotOrder) {
    auto sema = analyze(kTwoBases);
    auto& dLayout = sema->getClassTypes().at("D")->classLayout;
    auto& eLayout = sema->getClassTypes().at("E")->classLayout;

    ASSERT_NE(dLayout.primarySegment(), nullptr);
    ASSERT_NE(eLayout.primarySegment(), nullptr);
    ASSERT_EQ(dLayout.primarySegment()->entries.size(),
              eLayout.primarySegment()->entries.size())
        << "E 没有新虚函数，主表槽数不该变";
    const VTableEntry* dSlot = findPrimarySlot(dLayout, "g");
    const VTableEntry* eSlot = findPrimarySlot(eLayout, "g");
    ASSERT_NE(dSlot, nullptr);
    ASSERT_NE(eSlot, nullptr);
    EXPECT_EQ(dSlot->addressPointOffset, eSlot->addressPointOffset)
        << "同一槽在两个类里必须同一个字节偏移";
    ASSERT_TRUE(eSlot->method != nullptr);
    EXPECT_EQ(eSlot->method->name, "g");
    ASSERT_TRUE(dSlot->method != nullptr);
    EXPECT_NE(eSlot->method->mangledName, dSlot->method->mangledName)
        << "E 覆写后该槽必须改指 E 的实现";
}

// =============================================================================
// ⑤ 空派生类的尺寸要容得下全部基类子对象（BUGS.md B82）
// =============================================================================
TEST(VTableSegments, EmptyDerivedSizeCoversAllSubobjects) {
    auto sema = analyze(R"(
        struct A { virtual int f() { return 1; } };
        struct B { virtual int g() { return 2; } };
        struct D : A, B {};
        int main() { D d; return 0; }
    )");
    auto& layout = sema->getClassTypes().at("D")->classLayout;
    EXPECT_EQ(layout.totalSize, 16u) << "两根 _vptr 的对象不能是 8 字节";
    for (auto& base : layout.bases)
        EXPECT_LE(base.offset + 8u, layout.totalSize)
            << "基类子对象 " << base.baseClassName << " 越出对象尺寸";
}

// =============================================================================
// ⑥ 单继承没有【次】表段（判据不能把"有 vptr"当成"有次表"）
//   N4 之后段集合的第 0 段恒为主表，所以这里断言的是"只有主表一段"，
//   而不是"段集合为空"—— 后者是主表还没并进段集合时的旧形态。
// =============================================================================
TEST(VTableSegments, SingleInheritanceHasNoSegments) {
    auto sema = analyze(R"(
        struct A { virtual int f() { return 1; } };
        struct D : A { int f() { return 2; } };
        int main() { D d; A* pa = &d; return pa->f(); }
    )");
    auto& layout = sema->getClassTypes().at("D")->classLayout;
    ASSERT_EQ(layout.vtableSegments.size(), 1u) << "单继承只有主表段，没有次表段";
    EXPECT_TRUE(layout.vtableSegments[0].isPrimary);
    EXPECT_EQ(layout.vtableSegments[0].baseClassName, "D");
}
