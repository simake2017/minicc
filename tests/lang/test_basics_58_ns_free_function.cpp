// =============================================================================
// tests/lang/test_basics_58_ns_free_function.cpp
// 命名空间限定的自由函数与全局变量：同一个换算点答两种限定者
// =============================================================================
// 预期行为：编译 rc=0，运行 rc=22（与 clang++-18 逐值对拍）。
//   outer::use()  = inner::helper() * 2 + inner::gv = 4*2 + 5 = 13
//   outer::useD() = D::g() = inner::helper() + inner::gv = 4 + 5 = 9
//   合计 22
//   · 第一处（自由函数内）与第二处（类方法内）的【起点层不同】：
//     前者 m_currentClassName 为空 ⇒ 起点是命名空间 outer::inner；
//     后者起点是类 outer::D ⇒ 要逐级外溯到 outer:: 才找得到 inner。
//
// 考察理论点：
//   · [basic.lookup.qual]/1：限定名的首段可以是【命名空间】也可以是类 ——
//     两种限定者没有两条规则，只有一条（表里它们都是"引入作用域的名字"）。
//   · [basic.lookup.unqual]/7：起点层由内向外（当前类 → 外层命名空间 → 全局）。
//   · 自由函数 / 全局变量的符号键 = 【登记名】（outer::inner::helper），
//     源码写的相对限定名必须先换成登记名，CodeGen 才取得到符号。
//   ★ 本用例钉住的是"换算的来源"：表里既有命名空间名也有类名，一条规则通吃；
//     早先靠 inferCall / inferVar 各自的兜底扫描也能过，但那是第二套事实
//     （BUGS.md B79）。
// =============================================================================

namespace outer {
    namespace inner {
        int gv = 5;
        int helper() { return 4; }
    }

    // 起点的第一种形态：自由函数里，起点是命名空间 outer::inner
    int use() { return inner::helper() * 2 + inner::gv; }

    struct D {
        // 起点的第二种形态：类方法里，起点是类 outer::D ⇒ 外溯到 outer:: 命中 inner
        int g() { return inner::helper() + inner::gv; }
    };

    int useD() {
        D d;
        return d.g();
    }
}

int main() {
    return outer::use() + outer::useD();
}
