// =============================================================================
// 定位：全局类对象按值返回，预期退出码 43；考察对象复制与副本身份。
// 源码锚点：clang/lib/CodeGen/CGExpr.cpp:3620:EmitDeclRefLValue；[class.copy.elision]。
// 动机：副本必须覆盖末端字段，且不能与原对象共享存储。
// demo：g={5,0,19} => copy.last=19；copy.first=24 后 g.first 仍为 5。
//   单测 GlobalClass.ValueReturnCopiesFromGlobalAddress 检查 sret 的源地址。
// =============================================================================
struct S { int first; int middle; int last; };
S g;
S pick() { return g; }
int main() {
    g.first = 5;
    g.last = 19;
    S copy = pick();
    copy.first = 24;
    if (g.first != 5) return 101;
    return copy.first + copy.last;
}
