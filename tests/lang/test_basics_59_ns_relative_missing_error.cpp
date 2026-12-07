// =============================================================================
// tests/lang/test_basics_59_ns_relative_missing_error.cpp
// 相对限定名补不出来时，诊断必须说【用户写的名字】
// =============================================================================
// 预期行为：编译 rc=1，诊断 `[Semantic Error] 29:5: Base class 'inner::NoSuch' not found`
//   （clang++-18 同样拒收：error: expected class name，锚在 29:23 的 NoSuch 上；
//     ★ 本仓基类名没有独立 location，锚在类声明起点 —— 已登记的边界）。
//   · inner 本身是存在的（outer::inner），缺的是它的成员 NoSuch。
//   · 正确行为：换算失败 ⇒ 保留源码拼写 inner::NoSuch，诊断指向用户写过的东西。
//   · 反方向（本用例钉的）：若"算得出名字就返回"，诊断会变成 outer::inner::NoSuch
//     —— 一个用户从没写过的名字，根因被换算藏起来（learn/68 m3 的教训）。
//
// 考察理论点：
//   · [basic.lookup.qual]/1：限定名逐段解析，某段查不到 ⇒ 整个名字查不到，
//     不能"补一个看起来对的"。
//   · [basic.lookup.unqual]/7：首段的外溯只影响"限定者绑定到哪一层"，
//     不改变"末段是否存在"这一判定。
//   · 诊断口径：换算的输入是用户拼写，失败时输出也必须是用户拼写
//     （否则用户按诊断里的名字改代码，改不到点子上）。
// =============================================================================

namespace outer {
    namespace inner {
        struct B {
            int v;
        };
    }

    // inner 存在，但它里面没有 NoSuch ⇒ 必须拒收，且诊断里应保持 `inner::NoSuch`
    struct D : inner::NoSuch {
    };
}

int main() {
    return 0;
}
