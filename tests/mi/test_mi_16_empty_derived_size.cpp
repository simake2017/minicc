// =============================================================================
// 测试：自身无字段的派生类，尺寸必须容得下全部基类子对象（BUGS.md B82）
// =============================================================================
// 理论点：
//   - 对象尺寸 = 所有基类子对象 + 自身字段，按对齐补齐（[class.mem]/[class.size]）。
//     `struct D : A, B {}` 两个多态基类各带一根 _vptr ⇒ sizeof(D) = 16。
//   - 旧实现有一条"无字段且多态 ⇒ totalSize = 8"的捷径（只对"自己一根 vptr"成立），
//     命中后把 16 拍成 8 ⇒ 构造期写 B 子对象的 _vptr 落到对象外 8 字节。
//     这是**静默踩内存**：写进去的是指针，编译器不会报错，只有相邻数据被改才显形。
//   - 本用例把相邻对象摆在前面当 guard：越界写会把 guard 冲掉 ⇒ 返回 101。
//     guard 必须与 D 同处一个栈帧，且 slot 恰好在 D 的后面（声明顺序决定）。
//   - clang 对照：clang/lib/AST/RecordLayoutBuilder.cpp:RecordLayoutBuilder
//     以"已占用区间的右端"累加子对象，空派生类不会走任何捷径。
// 预期行为：
//   - sizeof(D) = 16（minicc 用 totalSize 表达的同一件事）
//   - guard 不被冲掉，`pb->g()` 返回 2，运行返回 2
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_mi_16_empty_derived_size) { minicc_gtest_body(); }
#endif
struct A {
    virtual int f() { return 1; }
};

struct B {
    virtual int g() { return 2; }
};

struct D : A, B {
    // 自身无字段：旧实现把尺寸拍成 8，B 子对象的 _vptr（偏移 8）写到对象外
};

int main() {
    int guard = 7;                 // 紧挨着 D 摆放，越界写先冲掉它
    D d;
    B* pb = &d;
    int r = pb->g();
    if (guard != 7) return 101;    // 尺寸不足的观测点
    return r;
}
