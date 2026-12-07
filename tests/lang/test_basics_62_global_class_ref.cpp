// =============================================================================
// 定位：全局类对象按引用返回，预期退出码 47；考察 [dcl.ref] 的别名身份。
// 源码锚点：clang/lib/CodeGen/CGExpr.cpp:3620:EmitDeclRefLValue。
// 动机：引用必须保留原对象身份，不能复制首字段或另建返回缓冲。
// demo：pick().last=36 => g.last=36；r.first=11 => g.first=11。
//   单测 GlobalClass.ReferenceReturnDoesNotCopy 检查返回路径没有 sret 复制。
// =============================================================================
struct S { int first; int middle; int last; };
S g;
S& pick() { return g; }
int main() {
    pick().last = 36;
    S& r = pick();
    r.first = 11;
    return g.first + g.last;
}
