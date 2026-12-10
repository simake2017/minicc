// =============================================================================
// tests/unit/test_layout_finalize.cpp —— 对象布局与虚表组「一次定稿」（N4 / learn/74）
// =============================================================================
// 考察理论点：
//   · [basic.align]：每个子对象按【自身对齐】落位（基类的对齐是递归最大值，
//     不是一律 8），对象尺寸补齐到最大对齐。
//     clang 对照：RecordLayoutBuilder.cpp:RecordLayoutBuilder::LayoutBase /
//     ASTRecordLayout::getAlignment。
//   · Itanium §2.5.2：一张 _ZTV = 若干【段】，第 0 段就是主表（offset-to-top 恒 0）。
//     主表不是另一种数据结构 —— 早先主表独走 ClassLayout::vtableEntries、
//     次表走 vtableSegments，CodeGen 分两路消费（N4 收成一套）。
//   · Itanium §2.4：thunk 调整量 = 目标方法所属子对象偏移 − 调用传入的子对象偏移。
//     旧口径用「段偏移取反」，只在目标属于本类时恰好成立（learn/74 探针 rc 88 vs 3）。
//   · 坐标分离：对象坐标（子对象偏移 / vptr 写入偏移）与 _ZTV 坐标
//     （段表头偏移 / 槽距地址点偏移）各归各位，不互相推算。
//
// 断言的是【性质】而非具体文本：
//   ① 段集合首段恒为主表，主表 vptr 写给对象 +0
//   ② 槽的 addressPointOffset = 槽序 × 8；段地址点 = _ZTV 内段偏移 + 16
//   ③ 对齐按子对象各自要求（Z 的 0/4/8、尺寸 12）
//   ④ 目标属于中间基类时 thunk 取差额，不是段偏移
//   ⑤ 菱形下段用自己的子对象路径，不借全局"先到先得"表
//
// 运行：
//   cmake --build build-linux --target unit_tests
//   && ./build-linux/unit_tests --gtest_filter='ClassLayoutFinalize.*'
// =============================================================================

#include <gtest/gtest.h>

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

const ClassLayout& layoutOf(const std::shared_ptr<SemanticAnalyzer>& sema,
                            const std::string& cls) {
    return sema->getClassTypes().at(cls)->classLayout;
}

const VTableSegment* findSegment(const ClassLayout& layout, const std::string& base) {
    for (auto& seg : layout.vtableSegments)
        if (seg.baseClassName == base) return &seg;
    return nullptr;
}

}  // namespace

// =============================================================================
// ① 段集合的首段恒为主表；主表 vptr 写给对象 +0
// =============================================================================
TEST(ClassLayoutFinalize, PrimarySegmentIsFirst) {
    auto sema = analyze(R"(
        struct A { virtual int f() { return 1; } };
        struct B { virtual int g() { return 2; } };
        struct D : A, B { int h() { return 3; } };
        int main() { D d; return 0; }
    )");
    const ClassLayout& d = layoutOf(sema, "D");
    ASSERT_FALSE(d.vtableSegments.empty());
    EXPECT_TRUE(d.vtableSegments[0].isPrimary)
        << "第 0 段必须是主表 —— 主表与次表是同一种东西（Itanium §2.5.2 的 vtable group）";
    EXPECT_EQ(d.vtableSegments[0].baseClassName, "D");
    EXPECT_EQ(d.vtableSegments[0].offset, 0u) << "主表 vptr 恒写在对象 +0";
    EXPECT_EQ(d.vtableSegments[0].offsetToTop, 0);
    EXPECT_EQ(d.vtableSegments[0].vtableSegmentOffset, 0u);

    ASSERT_NE(d.primarySegment(), nullptr);
    EXPECT_EQ(d.primarySegment(), &d.vtableSegments[0]);
}

// =============================================================================
// ①b 主表槽序 = 继承主基类槽序 + 新虚函数按声明顺序 + 只覆写次基类的槽追加在后
//     Itanium §2.5.2 / clang VTableBuilder：槽序是 ABI 契约，与 clang 逐槽同序。
// =============================================================================
TEST(ClassLayoutFinalize, PrimarySlotOrderFollowsDeclaration) {
    auto sema = analyze(R"(
        struct A { virtual int f() { return 1; } virtual int g() { return 2; } };
        struct B { virtual int h() { return 3; } };
        struct D : A, B { virtual int u() { return 4; } int h() { return 5; } };
        int main() { D d; return 0; }
    )");
    const ClassLayout& d = layoutOf(sema, "D");
    ASSERT_NE(d.primarySegment(), nullptr);
    auto& slots = d.primarySegment()->entries;
    ASSERT_EQ(slots.size(), 4u) << "主表 = A::f、A::g、D::u、D::h";
    EXPECT_EQ(slots[0].baseFunctionName, "f");
    EXPECT_EQ(slots[1].baseFunctionName, "g");
    EXPECT_EQ(slots[2].baseFunctionName, "u") << "本类新虚函数按声明顺序追加";
    EXPECT_EQ(slots[3].baseFunctionName, "h")
        << "只覆写次基类的函数也要在主表占一格，追加在最后（BUGS.md B80）";
    for (size_t i = 0; i < slots.size(); ++i)
        EXPECT_EQ(slots[i].addressPointOffset, i * 8);
}

// =============================================================================
// ② 槽距地址点的偏移 = 槽序 × 8；段地址点 = 段表头 + 16
// =============================================================================
TEST(ClassLayoutFinalize, SlotOffsetsAreAddressPointRelative) {
    auto sema = analyze(R"(
        struct A { virtual int f() { return 1; } virtual int g() { return 2; } };
        struct B { virtual int h() { return 3; } };
        struct D : A, B { int u() { return 4; } };
        int main() { D d; return 0; }
    )");
    const ClassLayout& d = layoutOf(sema, "D");
    uint32_t expectSeg = 0;
    for (auto& seg : d.vtableSegments) {
        EXPECT_EQ(seg.vtableSegmentOffset, expectSeg)
            << "段在 _ZTV 内必须首尾相接（[表头 16B][槽 8B × n]）";
        EXPECT_EQ(seg.addressPoint(), seg.vtableSegmentOffset + 16);
        for (size_t i = 0; i < seg.entries.size(); ++i) {
            EXPECT_EQ(seg.entries[i].addressPointOffset, i * 8)
                << "槽位偏移是【距地址点】的字节数，不是槽号";
        }
        expectSeg += 16 + static_cast<uint32_t>(seg.entries.size()) * 8;
    }
}

// =============================================================================
// ③ 对齐按子对象各自要求：Z : X, Y { int z; } ⇒ 0/4/8，尺寸 12，对齐 4
// =============================================================================
TEST(ClassLayoutFinalize, AlignmentMatchesClang) {
    auto sema = analyze(R"(
        struct X { int x; };
        struct Y { int y; };
        struct Z : X, Y { int z; };
        int main() { Z v; return 0; }
    )");
    const ClassLayout& z = layoutOf(sema, "Z");
    const FieldInfo* fx = z.findField("x");
    const FieldInfo* fy = z.findField("y");
    const FieldInfo* fz = z.findField("z");
    ASSERT_NE(fx, nullptr);
    ASSERT_NE(fy, nullptr);
    ASSERT_NE(fz, nullptr);
    EXPECT_EQ(fx->offset, 0u);
    EXPECT_EQ(fy->offset, 4u) << "基类按自身对齐 4 摆放，不是硬编码 8";
    EXPECT_EQ(fz->offset, 8u) << "字段起点按本字段对齐，不再多对齐一次 8";
    EXPECT_EQ(z.totalSize, 12u);
    EXPECT_EQ(z.alignment, 4u);
}

// =============================================================================
// ④ 主基类声明在第二位：仍占 0，声明在前的非多态基类顺延
// =============================================================================
TEST(ClassLayoutFinalize, PrimaryBaseDeclaredSecond) {
    auto sema = analyze(R"(
        struct Q { int q; };
        struct P { virtual int pf() { return 1; } };
        struct R : Q, P { int r; };
        int main() { R v; return 0; }
    )");
    const ClassLayout& r = layoutOf(sema, "R");
    ASSERT_EQ(r.bases.size(), 2u);
    const BaseSubobject* pSub = nullptr;
    const BaseSubobject* qSub = nullptr;
    for (auto& b : r.bases) {
        if (b.baseClassName == "P") pSub = &b;
        if (b.baseClassName == "Q") qSub = &b;
    }
    ASSERT_NE(pSub, nullptr);
    ASSERT_NE(qSub, nullptr);
    EXPECT_TRUE(pSub->isPrimary);
    EXPECT_EQ(pSub->offset, 0u) << "主基类 = 声明顺序上第一个多态基类，恒占 0";
    EXPECT_EQ(qSub->offset, 8u) << "Q 摆在 P（vptr 8 字节）之后，按自身对齐 4";
    EXPECT_EQ(r.totalSize, 16u);
}

// =============================================================================
// ⑤ 本类多态、无多态基类：vptr 占 0，字段从 8 起
// =============================================================================
TEST(ClassLayoutFinalize, SelfPolymorphicWithoutPolyBase) {
    auto sema = analyze(R"(
        struct B1 { int b; };
        struct S : B1 { virtual int sf() { return 1; } int s; };
        int main() { S v; return 0; }
    )");
    const ClassLayout& s = layoutOf(sema, "S");
    const FieldInfo* fb = s.findField("b");
    const FieldInfo* fs = s.findField("s");
    ASSERT_NE(fb, nullptr);
    ASSERT_NE(fs, nullptr);
    EXPECT_EQ(fb->offset, 8u) << "无主基类 ⇒ 自己 +0 留 vptr，基类从 8 起";
    EXPECT_EQ(fs->offset, 12u);
    EXPECT_EQ(s.totalSize, 16u);
}

// =============================================================================
// ⑥ thunk 调整量按目标子对象算：E : Y, D 的 A 段必须是 -16，不是 -32
// =============================================================================
TEST(ClassLayoutFinalize, ThunkUsesTargetSubobject) {
    auto sema = analyze(R"(
        struct A { int a; virtual int f() { return a; } };
        struct B { int b; virtual int h() { return b; } };
        struct D : B, A { int d; int f() { return d; } };
        struct Y { int y; virtual int g() { return y; } };
        struct E : Y, D { };
        int main() { E e; A* pa = &e; return pa->f(); }
    )");
    const ClassLayout& e = layoutOf(sema, "E");
    const VTableSegment* aSeg = findSegment(e, "A");
    ASSERT_NE(aSeg, nullptr) << "E 的 _ZTV 必须带上随 D 继承来的 A 段";
    EXPECT_EQ(aSeg->offset, 32u) << "A 子对象：Y(16) + D 内的 16";

    ASSERT_EQ(aSeg->entries.size(), 1u);
    auto& slot = aSeg->entries[0];
    ASSERT_TRUE(slot.method != nullptr);
    EXPECT_EQ(slot.method->name, "f");
    // 目标 D::f 要的是 D 子对象（偏移 16），调用方传 A 子对象（偏移 32）⇒ -16
    EXPECT_EQ(slot.targetSubobjectOffset, 16)
        << "目标方法属于【中间基类 D】，不是本类 E —— 必须沿 D 的子对象算";
    EXPECT_EQ(slot.thunkAdjust, -16)
        << "旧口径取「段偏移取反」会算成 -32，this 落到 Y 子对象（learn/74）";
}

// =============================================================================
// ⑦ 菱形：段用自己的子对象路径，不借全局"先到先得"表
// =============================================================================
TEST(ClassLayoutFinalize, DiamondSegmentUsesOwnSubobject) {
    auto sema = analyze(R"(
        struct X { int x; virtual int f() { return 7; } };
        struct P : X { };
        struct Q : X { };
        struct Diamond : P, Q { };
        int main() { Diamond d; Q* pq = &d; return pq->f(); }
    )");
    const ClassLayout& d = layoutOf(sema, "Diamond");
    const VTableSegment* qSeg = findSegment(d, "Q");
    ASSERT_NE(qSeg, nullptr);
    EXPECT_EQ(qSeg->offset, 16u) << "Q 子对象在 X(16) 之后";

    ASSERT_FALSE(qSeg->entries.empty());
    auto& slot = qSeg->entries[0];
    ASSERT_TRUE(slot.method != nullptr);
    EXPECT_EQ(slot.method->name, "f");
    // 槽指向 X::f，但必须是【Q 内部那个】X 子对象（相对 Q 偏移 0）
    EXPECT_EQ(slot.targetSubobjectOffset, 16)
        << "全局表先到先得会答 0（P 链上的 X）—— 段必须查自己那条路径";
    EXPECT_EQ(slot.thunkAdjust, 0) << "Q 内的 X 就在 Q 起点，无需调整";
}

// =============================================================================
// ⑧ vptr 写入范围必须落在对象内（尺寸不足会静默踩内存，BUGS.md B82 同族）
// =============================================================================
TEST(ClassLayoutFinalize, VptrWritesFitInsideObject) {
    auto sema = analyze(R"(
        struct A { virtual int f() { return 1; } };
        struct B { virtual int g() { return 2; } };
        struct D : A, B { };
        int main() { D d; return 0; }
    )");
    const ClassLayout& d = layoutOf(sema, "D");
    for (auto& seg : d.vtableSegments) {
        EXPECT_LE(seg.offset + 8u, d.totalSize)
            << "段 '" << seg.baseClassName << "' 的 vptr 会写到对象外";
    }
    EXPECT_EQ(d.totalSize, 16u);
}
