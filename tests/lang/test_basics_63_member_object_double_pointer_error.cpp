// =============================================================================
// 测试（错误用例）：`->` 只解一层指针 —— `C** pp; pp->v` 不能成为成员访问
// =============================================================================
// 理论点：
//   · [expr.ref]：`p->m` 先对 p 解一层指针（`(*p).m`），解出来的类型必须能让
//     成员查找成立。pp 是 `C**`，解一层得到 `C*` —— 仍是指针，不是类
//     ⇒ ill-formed。`normalizeObjectType` 的 derefPointer 用完即置假，
//     判据是"指针只解一次"（BUGS.md B89）。
//   · 反面教材：归一循环若忘了把标志置假，会一路剥到 C 而静默通过 ——
//     突变量 `deref-flag-kept` 就是抓这一条。
// 预期行为：rc=1，报错文案含
//   Cannot access member 'v' on non-class type 'C*'
// 对照 clang：clang++-18 -std=c++20 同样 rc=1（文案它为
//   `member reference base type 'C *' is not a structure or union`）。
// =============================================================================

struct C { int v; };

int f(C** pp) { return pp->v; }

int main() { return 0; }
