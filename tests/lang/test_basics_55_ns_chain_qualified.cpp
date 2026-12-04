// =============================================================================
// tests/lang/test_basics_55_ns_chain_qualified.cpp
// 限定名的两种「相对写法」：嵌套命名空间内用本层名、表达式里用相对路径
// =============================================================================
// 预期行为：编译 rc=0，运行 rc=25（与 clang++-18 逐值对拍）。
//   · `a::b` 内写 `b::C`   ⇒ b 是 a 的成员（外层可见）⇒ 解析成 a::b::C
//     修前：Base class 'b::C' not found
//   · `outer` 内写 `inner::Q::sv` ⇒ 静态成员的扁平键是 outer::inner::Q::sv
//     修前：Undefined variable 'inner::Q::sv'
//   ★ 两者是同一条判据的两张脸：换算要【逐级外溯】命名空间链，不能只拼当前整串
//     （a::b 那档会拼成 a::b::b::C，正确答案在再外一层的 a）。
//
// 考察理论点：
//   · [basic.lookup.unqual]/7：由内向外 —— 类作用域（含基类）→ 当前命名空间 →
//     逐级外层命名空间 → 全局。候选顺序就是这条链。
//   · [basic.lookup.qual]/1：限定名逐段解析，首段可以是命名空间（不只是类）。
//   · 静态数据成员的符号键 = 【登记类名】::成员名（[class.static.data]），
//     源码写相对路径时，回填给 CodeGen 的必须是登记键。
// =============================================================================

namespace a {
    namespace b {
        struct C {
            int v;
            C() { v = 8; }
            int baseVal() { return 2; }
        };
        struct D : b::C {                    // ← 相对写法一：a::b 内用 b 限定
            D() : C() {}
            int g() { return v + baseVal(); }   // 8 + 2 = 10
        };
    }
}

namespace outer {
    namespace inner {
        struct Q {
            int v;
            Q() { v = 3; }
            static int sv;
        };
    }
    int inner::Q::sv = 12;                   // 类外定义同样用相对写法

    struct E {
        int g() {
            inner::Q q;                      // ← 相对写法二：类型名
            return q.v + inner::Q::sv;       // 3 + 12 = 15
        }
    };
}

int main() {
    a::b::D d;
    outer::E e;
    return d.g() + e.g();                    // 10 + 15 = 25
}
