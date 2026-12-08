// =============================================================================
// tests/lang/test_basics_57_mi_thunk_adjust.cpp
// 多继承覆写：经次基类指针调用时，thunk 把 this 归顶到最派生对象
// =============================================================================
// 预期行为：编译 rc=0，运行 rc=52（与 clang++-18 逐值对拍）。
//   D : A, B（A 主基类在偏移 0，B 次基类在偏移 16）
//   A* pa = &d;  pa->f() ⇒ 直接调 D_f（this 已是 D 地址）     x(1) + 100 = 101
//   B* pb = &d;  pb->g() ⇒ 经 thunk：this = D+16 ⇒ addq $-16 归顶 ⇒ 读 D 的 y(7)
//                                                            7 + 200 = 207
//   合计 308，308 - 256 = 52
//
// 考察理论点：
//   · Itanium C++ ABI §2.4：**非虚**继承的 this 调整是**编译期常量**
//     （non-virtual thunk = `this += fixed; jmp`），不是运行期查表。
//   · 这个常量的唯一来源是 Sema：[relocate] 算出 BaseSubobject::offsetToTop
//     （= -(子对象偏移)），injectVTableAndRTTI 抄进 VTableSegment::offsetToTop 并填进
//     槽位；次表头的 offset-to-top 与 thunk 的 addq 都读它（learn/70、learn/73）。
//   ★ 覆写函数必须【读字段】：若只返回常量，this 错了也看不出来 ——
//     B68 的同款教训（无参方法看不出 this 错位，learn/66）。
//   ★ 构造必须显式写 `D() : A(), B()`：合成的默认构造不调基类构造（B68），
//     否则 x 未初始化，minicc 会给出与 clang 不同的值（51 vs 52）。
// =============================================================================

struct A {
    int x;
    A() { x = 1; }
    virtual int f() { return 10; }
};

struct B {
    int y;
    B() { y = 2; }
    virtual int g() { return 20; }
};

struct D : A, B {
    D() : A(), B() { y = 7; }
    int f() { return x + 100; }    // 读 A 子对象的字段 ⇒ x@0
    int g() { return y + 200; }    // 读 B 子对象的字段 ⇒ y@16（thunk 归顶后才对）
};

int main() {
    D d;
    A* pa = &d;
    B* pb = &d;
    return pa->f() + pb->g();      // 101 + 207 = 308 → rc 52
}
