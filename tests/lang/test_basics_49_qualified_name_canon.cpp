// =============================================================================
// tests/lang/test_basics_49_qualified_name_canon.cpp
// 限定名口径：可见名（源码拼写）与登记名（类声明表的键）之间的换算
// =============================================================================
// 预期行为：rc=44（与 clang++-18 对拍一致）
//   5（C::w） + 5（B::C::w） + 5（A::B::C::w）
//   + 9（限定调用按元数选 sm(int)） + 2（限定调用 sm()）
//   + 7（类内限定调用 A::f() 的隐式 this）
//   + 1（this->Base::v 的基类子对象偏移）
//   + 10（Bh::f() 绕过派生类 Dh::f 的隐藏） = 44
//
// 考察理论点：
//   · [basic.lookup.qual]/1：限定名**逐段**解析，每段以前一段解析出的类为上下文。
//     因此 `C` / `B::C` / `A::B::C` 在 A::B::C 内指同一个类 —— 而本仓类声明表 /
//     方法表 / 符号表用的键是登记名 `A::B::C`，两者只在嵌套类处不等。
//   · [basic.lookup.unqual]/7：[basic.scope.class]/2.1：短名的可见性由作用域链回答
//     （类自身 → 外层类 → 命名空间 → 全局）。
//   · [expr.ref]：限定调用 `A::f()` = 起点类 + 裸成员名，必须走类方法表（按元数选
//     重载）；同名不同元数的成员在名字表的 `类::成员` 键上互相覆盖。
//   · [expr.ref]/[class.static]：非静态成员经隐式 this 调用（限定者是当前类或其基类）；
//     静态成员按普通调用约定发射。
// =============================================================================

struct A {
    struct B {
        struct C {
            int w;
            C() { w = 5; }
            int getOwn()  { return C::w; }        // 可见名 = 类自身
            int getViaB() { return B::C::w; }     // 经外层类的嵌套表
            int getFull() { return A::B::C::w; }  // 完整登记名
        };
    };
    static int sm(int x) { return x; }            // 与下面那个同名不同元数
    static int sm()      { return 2; }
    int f() { return 7; }
    int g() { return A::f(); }                    // 类内限定调用 ⇒ 隐式 this
};

struct Base { int v; Base() { v = 1; } };
struct Mid : Base {
    int v;
    Mid() : Base() { v = 2; }
    int viaBase() { return this->Base::v; }       // 限定者是基类 ⇒ 取基类子对象偏移
};

struct Bh { int f() { return 10; } };
struct Dh : Bh {
    int f() { return 20; }                        // 隐藏基类版本
    int g()  { return Bh::f(); }                  // 限定名绕过隐藏 ⇒ 10
};

int main() {
    A::B::C c;
    A a;
    Mid m;
    Dh d;
    int sum = 0;
    sum = sum + c.getOwn();    // 5
    sum = sum + c.getViaB();   // 5
    sum = sum + c.getFull();   // 5
    sum = sum + A::sm(9);      // 9  ← 按元数选中 sm(int)，不是 sm()
    sum = sum + A::sm();       // 2
    sum = sum + a.g();         // 7
    sum = sum + m.viaBase();   // 1
    sum = sum + d.g();         // 10 ← 限定调用的起点类是 Bh（不是当前类 Dh）
    return sum;                // 44
}
