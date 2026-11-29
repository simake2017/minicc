// =============================================================================
// 测试：隐式特殊成员 —— 拷贝构造 / 移动构造 / 拷贝赋值 / 移动赋值
// =============================================================================
// 理论点：
//   · [class.copy.ctor]/1,5：同一个类名下的两个构造函数靠【首形参的引用形态】区分 ——
//     X(const X&) 是拷贝构造，X(X&&) 是移动构造。用户写了一个，编译器就不再合成同名
//     那一个（但另一个照合成）。
//   · [class.copy.assign]/2,4：拷贝赋值 / 移动赋值呢？—— 它们的名字都是 operator=，
//     所以"哪个是哪个"只能靠形参（const X& / X&&）判，不能靠名字。
//   · [class.prop]/1（可平凡复制）：本测试的**核心判据**。类的拷贝若可以按位完成，
//     `T b = a;` 就地逐字节复制；只要有用户声明的特殊成员或不可平凡复制的成员，
//     就必须发真实调用 —— 里面可能藏着逻辑。
//   · ★ 旧实现把"平凡"当成默认，无条件逐字节复制 ⇒ 用户写的拷贝构造【从未被调用】：
//     `struct S{int v; S(){v=1;} S(const S& o){v=o.v+100;}}; S b = a;`
//     clang 得 101、修前 minicc 得 1 —— 静默算错（BUGS.md B66）。
// 预期行为：rc=0（每个检查点用不同返回码定位失败的那一处）。
// 对照 clang：clang++-18 -std=c++20 同样 rc=0。
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_test_basics_40_main
static int minicc_test_basics_40_main();
TEST(Integration, test_basics_40_special_members) {
    EXPECT_EQ(minicc_test_basics_40_main(), 0);
}
#endif

// ── 用户写了拷贝构造：类【不可平凡复制】──
struct S {
    int v;
    S() { v = 1; }
    S(const S& o) { v = o.v + 100; }
};

// ── 用户写了拷贝构造的成员类：外层类的合成拷贝构造必须【递归调它】──
struct M {
    int v;
    M() { v = 2; }
    M(const M& o) { v = o.v + 10; }
};

struct Outer {
    M m;
    int k;
};

// ── 完全平凡：拷贝仍走逐字节复制（零行为变化）──
struct Trivial {
    int x;
    int y;
};

// ── 继承：基类字段与自身字段都在逐成员复制里 ──
struct Base {
    int bv;
    Base() { bv = 3; }
};

struct Derived : Base {
    int dv;
};

// ── 多态类：拷贝后 _vptr 必须仍是派生类的（虚调用派发不能被打回基类）──
struct Shape {
    int tag;
    Shape() { tag = 1; }
    virtual int id() { return 7; }
};

struct Circle : Shape {
    int r;
    Circle() { r = 5; }
    int id() override { return 9; }
};

int main() {
    // ① 拷贝初始化 `T b = a;` 调用用户的拷贝构造（旧实现在此静默逐字节复制）
    S a;
    S b = a;
    if (b.v != 101) return 1;

    // ② 直接初始化 `T c(a);` 同样选中同一个拷贝构造（两条路径同一份符号）
    S c(a);
    if (c.v != 101) return 2;

    // ③ 赋值：S 没写 operator= ⇒ 用合成的拷贝赋值（逐成员复制，不走拷贝构造）
    S d;
    d = a;
    if (d.v != 1) return 3;

    // ④ 合成的拷贝构造递归调用成员的拷贝构造（Outer 自己没写任何特殊成员）
    Outer o;
    o.m.v = 5;
    o.k = 6;
    Outer o2 = o;
    if (o2.m.v != 15) return 4;
    if (o2.k != 6) return 5;

    // ⑤ 平凡类：拷贝初始化仍是逐字节复制，值原样带过
    Trivial t1;
    t1.x = 4;
    t1.y = 7;
    Trivial t2 = t1;
    if (t2.x != 4) return 6;
    if (t2.y != 7) return 7;

    // ⑥ 继承链：基类字段与派生类字段都被复制
    Derived dv;
    dv.bv = 8;
    dv.dv = 9;
    Derived dw = dv;
    if (dw.bv != 8) return 8;
    if (dw.dv != 9) return 9;

    // ⑦ 多态类：拷贝后 _vptr 仍是派生类的（虚调用派发不回退到基类实现）
    Circle ci;
    ci.r = 11;
    ci.tag = 2;
    Circle cj = ci;
    if (cj.id() != 9) return 10;
    if (cj.r != 11) return 11;
    if (cj.tag != 2) return 12;

    return 0;
}
