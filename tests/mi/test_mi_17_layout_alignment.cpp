// =============================================================================
// 测试：基类子对象与字段按【各自对齐】摆放，尺寸与 clang 一致（learn/74）
// =============================================================================
// 理论点：
//   - [basic.align]：每个子对象（基类 / 字段）的起始偏移必须是它自身对齐的倍数，
//     对象总大小补齐到最大对齐。基类的对齐是【递归最大值】而不是"一律 8"。
//   - 旧实现在两处硬编码 8：基类摆放 alignTo(place, 8)、自身字段起点 alignTo(x, 8)。
//     后果：`struct X{int x;}; struct Y{int y;}; struct Z : X, Y { int z; };`
//       clang  ⇒ 0 / 4 / 8，sizeof = 12
//       minicc ⇒ 0 / 8 / 16，sizeof = 20   （一律多算 8 字节填充）
//     字段值与偏移一致时运行结果碰巧相同，所以这条偏差【没有症状】——
//     只有把偏移暴露到运行值上（或与 clang 比 sizeof）才看得见。
//   - 主基类恒占 0（Itanium 动态主基类），其余基类按声明顺序、各自对齐摆放；
//     主基类声明在第二位时同样成立。
//   - clang 对照：clang/lib/AST/RecordLayoutBuilder.cpp:RecordLayoutBuilder::LayoutBase
//     用基类自己的 ASTRecordLayout::getAlignment() 对齐，不写死 8。
// 预期行为：
//   - Z 的 x/y/z 在 0/4/8（声明顺序），sum() = 6
//   - R : Q, P（P 是第一个多态基类）⇒ P 占 0，Q 摆在 P 之后
//   - S 自身多态、无多态基类 ⇒ vptr 占 0，字段从 8 起
//   - 运行返回 (6 + 540 + 11) % 251 = 55（与 clang 逐字节一致）
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_mi_17_layout_alignment) { minicc_gtest_body(); }
#endif
// 两个非多态基类：各自对齐 4 ⇒ Y 必须落在 4，而不是 8
struct X {
    int x;
};

struct Y {
    int y;
};

struct Z : X, Y {
    int z;
    int sum() { return x + y + z; }
};

// 主基类声明在【第二位】：P 是第一个多态基类 ⇒ 仍占 0，Q 顺延
struct P {
    virtual int pf() { return 1; }
};

struct Q {
    int q;
};

struct R : Q, P {
    int r;
};

// 本类自己多态、没有多态基类 ⇒ vptr 占 0，字段从 8 起
struct S {
    virtual int sf() { return 5; }
    int s;
};

int main() {
    Z z;
    z.x = 1;
    z.y = 2;
    z.z = 3;
    int a = z.sum();                 // 6 —— 偏移错则读到错误的字段

    R r;
    r.q = 4;
    r.r = 5;
    int b = r.q * 10 + r.r * 100;    // 540 —— 主基类声明在第二位时 Q/r 的偏移

    S s;
    s.s = 6;
    int c = s.s + s.sf();            // 11 —— vptr 占 0 时字段仍从 8 起

    return (a + b + c) % 251;        // 557 % 251 = 55
}
