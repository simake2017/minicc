// =============================================================================
// 测试：成员调用的两条判据 —— 对象类型归一 + 调用点实参个数
// =============================================================================
// 考察理论点：
//   decltype 探测的语义是"这个表达式能不能成立"，而"能不能成立"由过载决议的
//   可行性第一步裁决（[over.match.funcs]/1：形参个数必须能对上），
//   不是由"类里有没有这个**名字**"裁决。
//
//   两个独立缺口叠在一起才让探测答错：
//     ① 对象类型归一（[expr.ref]）：`std::declval<T>()` 给的是 `T&&`，
//        `T& r` 给的是引用 —— 不剥引用/const 就认不出"这是类"，
//        调用会掉进"按 callee 类型"的无择优兜底路径；
//     ② 实参个数筛选（[over.match.funcs]）：`int begin(int)` 与零实参调用
//        `declval<T>().begin()` 不匹配，替换必须失败（回退主模板），
//        而不是"找到同名方法就算成立"。
//
// 预期行为（返回值编码期望，全对 rc=95）：
//   is_range<Container>     = true    （begin() + end() 齐全）        +1
//   is_range<OnlyInt>       = false   （只有 begin(int)，个数不符）    +2
//   is_range<HalfRange>     = false   （只有 begin()，缺 end()）       +4
//   is_at<Indexable>        = true    （at(int) 与一实参调用匹配）     +8
//   is_at<NoArgAt>          = false   （只有 at()，个数不符）          +16
//   is_range<Indexable>     = false   （一个成员都没有）               +32 → 不加
//   b.f(7)                  = 7       （重载按元数选 f(int)）          +64
//
// 编译过程中的关键日志（修前的形状对照）：
//   修前：  [declval] std::declval<OnlyInt>() → OnlyInt&&
//           [member] OnlyInt.begin() → int    (method)      ← 只按名字，假阳性
//           [call] begin() → int (callee type)              ← 无择优的兜底
//   修后：  [call] Container.begin(0 args) → int    [class-scoped member call]
//           [sfinae] [Semantic Error] ...: No member 'begin' in class 'OnlyInt'
//           [sfinae] ⚡ 发出替换失败信号（直接上下文内 → 可被吸收为软失败）
//
// 对照 clang：clang++-18 -std=c++20 编译本文件，退出码一致（95）。
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_tmpl_86_member_call_arity_probe) { minicc_gtest_body(); }
#endif
#ifdef __clang__
#include <type_traits>
#include <utility>
#endif

struct Container { int begin() { return 1; } int end() { return 2; } };
struct OnlyInt   { int begin(int x) { return x; } int end() { return 3; } };
struct HalfRange { int begin() { return 4; } };
struct Indexable { int at(int i) { return i * 2; } };
struct NoArgAt   { int at() { return 9; } };

// 重载形态：`b.f(7)` 必须落到 `f(int)`（非虚），而不是先注册的 `f()`（虚）。
// 观测点是 `[member] Base.f() → int    (method)` —— 带 (method, virtual) 说明
// inference 层仍按裸名取首命中，选错了重载。
struct Base { virtual int f() { return 1; } int f(int x) { return x; } };

template <typename T, typename = void> struct is_range : public std::false_type {};
template <typename T>
struct is_range<T, std::void_t<decltype(std::declval<T>().begin()),
                               decltype(std::declval<T>().end())>>
    : public std::true_type {};

template <typename T, typename = void> struct is_at : public std::false_type {};
template <typename T>
struct is_at<T, std::void_t<decltype(std::declval<T>().at(0))>>
    : public std::true_type {};

int main() {
    int rc = 0;
    if (is_range<Container>::value)   rc = rc + 1;
    if (!is_range<OnlyInt>::value)    rc = rc + 2;
    if (!is_range<HalfRange>::value)  rc = rc + 4;
    if (is_at<Indexable>::value)      rc = rc + 8;
    if (!is_at<NoArgAt>::value)       rc = rc + 16;
    if (is_range<Indexable>::value)   rc = rc + 32;
    Base b;
    if (b.f(7) == 7)                  rc = rc + 64;
    return rc;
}
