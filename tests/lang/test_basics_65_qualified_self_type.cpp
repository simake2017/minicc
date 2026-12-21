// =============================================================================
// 测试（正例）：类体内用限定拼写引用自身类（injected-class-name 的限定形态）
// =============================================================================
// 理论点：
//   · [class]/2 注入类名：类名在类作用域内是成员名，`A::B` 写在 `B` 内与裸名
//     `B` 指向同一个类型（clang 进类体前就把类名 push 进作用域）。
//   · 本仓的类类型登记（m_classTypes / 符号表）在本类字段解析【之后】，类内
//     自引用只能靠 lookupVisibleType ② 的 self 捷径 —— B90 给 self 判据加的
//     「裸名」要求把限定拼写挡掉了：命名空间内报 unknown type name、
//     嵌套类走限定分支无限递归（BUGS.md B91，docs/learn/81）。
//   · 修后判据 = 换算登记名 == 当前类（registered == cls），裸名与限定拼写
//     同指自身；日志口径不变（限定拼写不打 [sema:self]）。
//
// 预期行为（返回值编码期望，全对 rc=31）：
//   b.v == 3                     （命名空间类限定自名字段）      +1
//   b.read() == 5                （方法体内局部 `A::B tmp;`）   +2
//   pb->self->v == 3             （自指指针真的连回自己）        +4
//   pi->p->w == 7                （嵌套类 `Outer::Inner`）       +8
//   pl->self->z == 11            （三层嵌套 `Outer::Deep::Leaf`）+16
//
// 对照 clang：clang++-18 -std=c++20 编译本文件，退出码一致（31）。
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_basics_65_qualified_self_type) { minicc_gtest_body(); }
#endif

namespace A {
struct B {
    A::B* self;              // 命名空间内：限定拼写的自身类
    int v;
    int read() {
        A::B tmp;            // 方法体里同样是类作用域
        tmp.v = 5;
        return tmp.v;
    }
};
}

struct Outer {
    struct Inner {
        Outer::Inner* p;     // 嵌套类：限定拼写的自身类
        int w;
    };
    struct Deep {
        struct Leaf {
            Outer::Deep::Leaf* self;   // 三层相对限定拼写
            int z;
        };
    };
};

int main() {
    int rc = 0;

    A::B b;
    b.v = 3;
    if (b.v == 3) rc = rc + 1;
    if (b.read() == 5) rc = rc + 2;

    A::B* pb = &b;
    pb->self = pb;
    if (pb->self->v == 3) rc = rc + 4;

    Outer::Inner i;
    i.w = 7;
    Outer::Inner* pi = &i;
    pi->p = pi;
    if (pi->p->w == 7) rc = rc + 8;

    Outer::Deep::Leaf l;
    l.z = 11;
    Outer::Deep::Leaf* pl = &l;
    pl->self = pl;
    if (pl->self->z == 11) rc = rc + 16;

    return rc;
}
