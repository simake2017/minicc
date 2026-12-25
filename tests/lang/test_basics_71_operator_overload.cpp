// =============================================================================
// tests/lang/test_basics_71_operator_overload.cpp
// M0 运算符重载：[] / () / * / ++ / 非成员 < / 用户 operator=
// =============================================================================
// 预期行为：编译 rc=0，运行 rc=127（与 clang++-18 逐值对拍）。
//   Vec::operator[](int)        v[1] = 7; v[1] == 7        +1
//   Vec::operator=(int)         v = 5; v.data[0] == 5      +2
//   Vec::operator()(int, int)   v(2, 3) == 5               +4
//   Vec::operator*()            *v == 5                    +8
//   Vec::operator++()           ++v == 6                   +16
//   operator<(const Vec&, ...)  w < v                      +32
//   Box::operator=(const Box&)  a = b; a.v == 101          +64
//   Vec::operator+/-(int)       结果正确才不加罚分（+128/+64 仅用于防回归）
//   合计 127（+ / - 失败则 rc 偏离 127）。
//
// 考察理论点：
//   · [over.oper]：运算符按名字 operator@ 走普通重载决议；成员候选的显式实参
//     不含隐式对象，非成员候选含全部操作数。
//   · [over.ass]/[over.sub]：`v[i] = x` 的写回依赖 operator[] 返回左值引用；
//     CodeGen 对引用返回走“返回地址”约定（return 取址），赋值目标写回该地址。
//   · 符号定名：operator[]/operator()/operator< 不能直接净化为 `operator_`，
//     否则多个运算符在汇编层撞成同一标签。
// =============================================================================

#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_basics_71_operator_overload) { minicc_gtest_body(); }
#endif

struct Vec {
    int data[4];
    Vec() { data[0] = 1; data[1] = 2; data[2] = 3; data[3] = 4; }
    int& operator[](int i) { return data[i]; }
    int operator()(int a, int b) { return a + b; }
    int operator*() { return data[0]; }
    int operator++() { data[0] = data[0] + 1; return data[0]; }
    int operator+(int x) { return data[0] + x; }
    int operator-(int x) { return data[0] - x; }
    Vec& operator=(int v) { data[0] = v; return *this; }
};

bool operator<(const Vec& a, const Vec& b) { return a.data[0] < b.data[0]; }

struct Box {
    int v;
    Box() { v = 1; }
    Box& operator=(const Box& o) { v = o.v + 100; return *this; }
};

int main() {
    Vec v;
    int rc = 0;
    v[1] = 7;
    if (v[1] == 7) rc = rc + 1;
    v = 5;
    if (v.data[0] == 5) rc = rc + 2;
    if (v(2, 3) == 5) rc = rc + 4;
    if (*v == 5) rc = rc + 8;
    if (++v == 6) rc = rc + 16;
    if (v + 1 != 7) rc = rc + 128;
    if (v - 1 != 5) rc = rc + 64;
    Vec w;
    if (w < v) rc = rc + 32;
    Box a;
    Box b;
    a = b;
    if (a.v == 101) rc = rc + 64;
    return rc;
}
