// =============================================================================
// 测试：成员访问的对象类型归一 —— 剥 const/引用可多层，指针只解一层
// =============================================================================
// 考察理论点：
//   [expr.ref] 的成员访问要先对对象表达式做类型归一：剥掉引用与顶层 const
//   （它们只是包装，不影响"这是哪个类"），`->` 再解一层指针。
//   ★ 本仓的 Type 是语法骨架 —— 引用和 const 都是节点，不像 clang 那样
//     表达式类型从不带引用（[expr.type]/1）/ const 随 QualType 处理，
//     所以这一步必须显式做，而且必须做成【循环】而不是固定顺序的单趟：
//       `const C* const p` 是 Const(Pointer(Const(C))) —— 外层 const 让
//       "箭头解指针"那一步落空，剥出指针后没人回头解引用。
//
// 预期行为（返回值编码期望，全对 rc=63）：
//   f1(const C* const)  → p->v    字段访问（两层 const + 指针）  +1
//   f2(C* const)        → p->v    指针外层 const                 +2
//   f3(const C*)        → p->v    指针指向 const 对象            +4
//   f4(const C&)        → r.v     引用内 const（回归，不变）     +8
//   g1(const C* const)  → p->get()  成员调用走 inferCall 归一    +16
//   g2(C* const)        → p->get()  成员调用走 inferCall 归一    +32
//
// 编译过程中的关键日志（修前对照）：
//   修前：  const C* const p; p->v  ⇒  Cannot access member 'v' on non-class type 'const C*'
//           C* const p;       p->v  ⇒  Cannot access member 'v' on non-class type 'C*'
//   修后：  [member] C.v → int    (offset=0, size=4)
//           [member] C.get() → int    (method) / [call] C.get(0 args) → int
//
// 对照 clang：clang++-18 -std=c++20 编译本文件，退出码一致（63）。
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_tmpl_87_member_object_normalize) { minicc_gtest_body(); }
#endif
#ifdef __clang__
#include <type_traits>
#include <utility>
#endif

struct C {
    int v;
    int get() const { return v; }
};

int f1(const C* const p) { return p->v; }
int f2(C* const p)       { return p->v; }
int f3(const C* p)       { return p->v; }
int f4(const C& r)       { return r.v; }
int g1(const C* const p) { return p->get(); }
int g2(C* const p)       { return p->get(); }

int main() {
    C c;
    c.v = 3;
    int rc = 0;
    if (f1(&c) == 3) rc = rc + 1;
    if (f2(&c) == 3) rc = rc + 2;
    if (f3(&c) == 3) rc = rc + 4;
    if (f4(c)  == 3) rc = rc + 8;
    if (g1(&c) == 3) rc = rc + 16;
    if (g2(&c) == 3) rc = rc + 32;
    return rc;
}
