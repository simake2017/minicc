// =============================================================================
// 测试：Parser 协作者端到端 —— 默认实参表达式 / 数组 type-id / 比较表达式实参
// =============================================================================
// 考察理论点：
//   · [temp.param]/12 默认实参按形参种类解析：类型走 type-id、非类型走表达式；
//     依赖前序值形参的默认表达式由替换 + 常量折叠物化。
//   · [dcl.array] 数组声明符后缀属于 type-id：模板实参、using/typedef、形参表与
//     默认类型实参都要能带 `[N]`。
//   · [temp.arg]/2 模板实参的 type-id/表达式分界由解析器试探给出；比较表达式
//     `K<true < false>` / `L<'a' < 'b'>` 不再被首 Token 白名单漏掉。
//
// 预期行为（返回值编码期望，全对 rc=255）：
//   a.a[3]   == 1    （A<>：M=3，N=M+1=4）                 +1
//   f.f[1]   == 2    （F<>：C=B&&false=false，数组长度 2）  +2
//   g.g[4]   == 4    （G<>：auto K=L+1，long 形态）         +4
//   h.h[1]   == 8    （H<>：X=Ch+1=98，长度 2）             +8
//   k.v[1]   == 16   （K<true < false>：比较表达式实参）   +16
//   l.v[2]   == 32   （L<'a' < 'b'>：字符比较表达式实参）  +32
//   x[2]+y[3]+z.v[1]==192 （using/typedef 数组 + Box<int[2]>）+64
//   ar.v[1]+t[2]+d.a[2]==384 （默认类型数组 / 别名默认值 / 依赖类型默认）+128
//
// 对照 clang：clang++-18 -std=c++20 编译本文件，退出码一致（255）。
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_tmpl_89_parser_defaults_arrays) { minicc_gtest_body(); }
#endif
#ifdef __clang__
#include <type_traits>
#include <utility>
#endif

template<int M = 3, int N = M + 1>
struct A { int a[N]; };

template<bool B = true, bool C = B && false>
struct F { int f[C ? 1 : 2]; };

template<long L = 4L, auto K = L + 1>
struct G { int g[K]; };

template<char Ch = 'a', int X = Ch + 1>
struct H { int h[X - 96]; };

template<bool B> struct K { int v[B ? 1 : 2]; };
template<char C> struct L { int v[C > 96 ? 3 : 4]; };

template<class T> struct Box { T v; };
template<class T = int[2]> struct Arr { T v; };
template<int N, class T = int[N]> struct Dep { T a; };

template<int N = 1 + 2> using TA = int[N];
using A3 = int[3];
typedef int IA[4];

int sumParam(int p[3]) { p[1] = 5; return p[1]; }

int main() {
    int rc = 0;

    A<> a;
    a.a[3] = 1;
    if (a.a[3] == 1) rc = rc + 1;

    F<> f;
    f.f[1] = 2;
    if (f.f[1] == 2) rc = rc + 2;

    G<> g;
    g.g[4] = 4;
    if (g.g[4] == 4) rc = rc + 4;

    H<> h;
    h.h[1] = 8;
    if (h.h[1] == 8) rc = rc + 8;

    K<true < false> k;
    k.v[1] = 16;
    if (k.v[1] == 16) rc = rc + 16;

    L<'a' < 'b'> l;
    l.v[2] = 32;
    if (l.v[2] == 32) rc = rc + 32;

    A3 x;
    IA y;
    Box<int[2]> z;
    x[2] = 64;
    y[3] = 64;
    z.v[1] = 64;
    if (x[2] + y[3] + z.v[1] == 192) rc = rc + 64;
    if (sumParam(y) == 5) rc = rc + 0;

    Arr<> ar;
    TA<> t;
    Dep<3> d;
    ar.v[1] = 128;
    t[2] = 128;
    d.a[2] = 128;
    if (ar.v[1] + t[2] + d.a[2] == 384) rc = rc + 128;

    return rc;
}
