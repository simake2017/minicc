// =============================================================================
// 测试：空模板实参列表 `S<>` 与跨层默认实参（[temp.arg.explicit] × [temp.param]/12）
// =============================================================================
// 理论点：
//   - Empty ≠ Absent：`S<>` 与裸 `S` 的实参表都是空的，语义却相反 —— 前者是
//     模板 id（实参由默认实参补齐），后者是模板名（不是类型）。
//     clang 里 `S<>` 建成 TemplateSpecializationType（实参可为空），裸 `S` 是
//     另一个 AST 节点；本仓用 Type::hasExplicitArgs 承载这条事实。
//   - 默认实参可依赖【外层】形参（[temp.param]/12）：内层 `template<class A = T>`
//     的 T 属于外层。外层实例化的那一刻，搬运内层模板时必须把 A 的默认实参
//     一起固化，否则 A 会绑到一个悬空的形参名上。
//   - 静默错误形态：不固化时字段宽度是 0（形参名当类型），值小的时候看不出来。
//     本用例用 2^32 越界值把「long 还是 int」暴露成返回值差异。
// 预期行为（minicc 与 clang++-18 -std=c++20 同值）：
//   S<>                      ⇒ A := int
//   Outer<int>::Inner<>      ⇒ A := int,  T := int
//   Outer<long>::Inner<>     ⇒ A := long, T := long
//   `Outer<long>::Inner<>` 的字段存 2^32 → 能原样读回（long 8 字节）
//   返回 3*1 + 5*2 + 7*3 + 9*4 = 70
// 关键日志（Phase 4）：
//   ║   [clone:tparam] default argument of 'A': T → int      ← 跨层固化
//   [sema:targ] ⤷ default argument filled: 'A' := int       ← 空表补齐
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_tmpl_84_empty_template_args) { EXPECT_EQ(minicc_gtest_body(), 70); }
#endif

template<class A = int>
struct S {
    A v;
};

template<class T>
struct Outer {
    template<class A = T>
    struct Inner {
        A v;
        T w;
    };
};

int main() {
    S<> s;
    s.v = 3;

    Outer<int>::Inner<> a;
    a.v = 5;
    a.w = 7;

    Outer<long>::Inner<> b;
    b.v = 4294967296L;   // 2^32：只有 8 字节的 long 存得住
    b.w = 4294967297L;

    if (b.v != 4294967296L) return 100;   // A 若还是 int ⇒ 截断成 0
    if (b.w != 4294967297L) return 101;   // T 若还是 int ⇒ 同样截断

    return s.v * 1 + a.v * 2 + a.w * 3 + 9 * 4;   // 70
}
