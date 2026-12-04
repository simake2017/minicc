// =============================================================================
// tests/lang/test_basics_52_base_class_canon.cpp
// 基类名的口径：相对写法（类内 / 命名空间内）必须换算成登记名
// =============================================================================
// 预期行为：rc=26（与 clang++-18 对拍一致）
//   5（Outer::D：基类方法 base()=1 + 字段 v=4）
//   + 5（ns::E：继承同命名空间的 B）
//   + 9（a::b::Y：继承外层命名空间 a 的 X）
//   + 7（outer::D2：基类写成带段的相对名 inner::Q）
//   = 26
//
// 考察理论点：
//   · [class.derived]/1 + [basic.lookup.unqual]/7：基类子句里的名字按类型名解析，
//     顺序是"类作用域 → 命名空间链（逐级外溯）→ 全局"。
//   · 本仓的类**登记名**带作用域（嵌套类加外层前缀、命名空间成员加命名空间前缀），
//     而 `ClassDecl::baseClassNames` 存的是**源码写法** —— 两者只在相对写法下不等。
//   · 换算必须【写回 AST】：下游消费点有八个（m_classTypes 查找 ×3、基类链 BFS ×3、
//     类图邻接表、CodeGen 的 RTTI 表），各写一遍就必然漂移（learn/67 的教训）。
//   · ★ 其中的 BFS 消费点在本用例里是真被走到的：`base()` / `cnt()` 这类**基类方法
//     的裸调用**靠 [class.member.lookup] 沿基类链推进，走的就是 baseClassNames。
// =============================================================================

struct Outer {
    struct Inner {
        int v;
        Inner() { v = 4; }
        int base() { return 1; }
    };
    struct D : Inner {                       // ① 类内相对名
        D() : Inner() {}
        int g() { return base() + v; }       //    base() 走基类链 BFS ⇒ 5
    };
};

namespace ns {
    struct B {
        int w;
        B() { w = 5; }
    };
    struct E : B {                           // ② 命名空间内裸名
        E() : B() {}
        int g() { return w; }                //   ⇒ 5
    };
}

namespace a {
    struct X {
        int p;
        X() { p = 9; }
    };
    namespace b {
        struct Y : X {                       // ③ 跨层：继承外层命名空间的 X
            Y() : X() {}
            int g() { return p; }            //   ⇒ 9
        };
    }
}

namespace outer {
    namespace inner {
        struct Q {
            int r;
            Q() { r = 7; }
        };
    }
    struct D2 : inner::Q {                   // ④ 命名空间内带段相对名
        D2() : Q() {}
        int g() { return r; }                //   ⇒ 7
    };
}

int main() {
    Outer::D  d1;
    ns::E     e;
    a::b::Y   y;
    outer::D2 d2;
    return d1.g() + e.g() + y.g() + d2.g();  // 5 + 5 + 9 + 7 = 26
}
