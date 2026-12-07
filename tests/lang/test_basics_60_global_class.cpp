// =============================================================================
// 定位：全局类对象字段读写，预期退出码 37；考察静态存储与对象地址表示。
// 源码锚点：clang/lib/CodeGen/CodeGenModule.cpp:6364:EmitGlobalVarDefinition；
//   clang/lib/CodeGen/CGExpr.cpp:3620:EmitDeclRefLValue。
// 动机：单字段只暴露取址错误，超过 8 字节才能同时暴露存储不足。
// demo：g.first=11、g.last=26 => 37；未写入的 g.middle => 0。
//   单测 GlobalClass.StorageUsesCompleteLayout 从汇编侧检查完整尺寸。
// =============================================================================
struct S { int first; int middle; int last; };
S g;
int guard;
int main() {
    if (g.middle != 0) return 101;
    guard = 7;
    g.first = 11;
    g.last = 26;
    if (guard != 7) return 102;
    return g.first + g.last;
}
