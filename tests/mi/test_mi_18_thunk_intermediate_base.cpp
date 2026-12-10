// =============================================================================
// 测试：thunk 的调整量按「目标方法所属子对象」算，不是「段偏移取反」（learn/74）
// =============================================================================
// 理论点：
//   - Itanium C++ ABI §2.4：non-virtual thunk = `this += 常量; jmp 目标函数`。
//     常量 = 目标方法需要的子对象地址 − 调用方传进来的子对象地址。
//   - 旧实现把常量当成「段偏移取反」（-= 段子对象偏移），只在【目标方法属于本类】
//     时恰好成立。一旦目标方法属于【中间基类】就静默算错：
//       struct A{int a; virtual int f();}  struct B{int b; ...}
//       struct D : B, A { int d; int f(){return d;} }   // D 覆写 A::f ⇒ A 段装 thunk
//       struct E : Y, D {}                              // Y 多态主基类，D 次基类
//     E 的 A 段：槽要指 D::f（E 没覆写，照抄 D 的段），调用方经 A* 传 &E+32，
//     而 D::f 要的是 &E+16 ⇒ 调整量必须是 -16；旧口径取"段偏移取反" = -32，
//     this 落到 Y 子对象上 ⇒ 读到的 d 是别的字节（实测 rc 88 vs clang 3）。
//   - 覆写方法必须【读字段】：只返回常量则 this 错位看不出来（learn/66 的同款教训）。
// 预期行为：
//   - pa->f() = 3（D::f 读 e.d）
//   - pb->h() = 4（D::h 读 e.d + 1，经 0 调整量的直接引用）
//   - py->g() = 7（主表槽）
//   - 运行返回 3 + 40 + 700 = 743 → 743 % 256 = 231，与 clang 一致
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_mi_18_thunk_intermediate_base) { minicc_gtest_body(); }
#endif
struct A {
    int a;
    virtual int f() { return a; }
};

struct B {
    int b;
    virtual int h() { return b; }
};

// D：B 主基类、A 次基类；覆写 A::f ⇒ A 段里是 D::f（带 thunk）
struct D : B, A {
    int d;
    int f() { return d; }
    int h() { return d + 1; }
};

struct Y {
    int y;
    virtual int g() { return y; }
};

// E：Y 主基类、D 次基类 ⇒ 继承 D 的 A 段，但 D 在 E 里不在 0 处
struct E : Y, D {
};

int main() {
    E e;
    e.y = 7;
    e.d = 3;
    e.a = 10;
    e.b = 2;

    A* pa = &e;          // A 子对象在 E 里偏移 32
    B* pb = &e;          // B 子对象在 E 里偏移 16
    Y* py = &e;

    int r = pa->f();         // 3  —— 经 -16 的 thunk 归顶到 D 子对象
    r = r + pb->h() * 10;    // 40 —— D 段里直接引用，无需调整
    r = r + py->g() * 100;   // 700 —— 主表槽
    return r;                // 743 % 256 = 231
}
