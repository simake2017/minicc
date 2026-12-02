// =============================================================================
// tests/lang/test_basics_46_member_name_outside_error.cpp
// 成员名在类外不可见（[basic.lookup.unqual]/6）—— 裸调用
// =============================================================================
// 预期行为：
//   minicc 拒收，rc=1，文案 `use of undeclared identifier 'f'`
//   clang++-18 同文案（位置 2:21）
//
// 考察理论点：
//   · [basic.lookup.unqual]/6：成员名只在类作用域内可见。`f()` 在 main 里
//     根本没有名字可查 —— 这不是访问控制（不是 private/public 问题），是**作用域**问题。
//   · ★ 修前 minicc **编译通过、运行 SIGSEGV**：成员方法在 m_functionMap 里
//     占了裸名键，类外裸调用直接命中并发射成员调用，而 `this` 从未被传（BUGS.md B70）。
//   · 对照 clang：非限定查找失败 ⇒ DiagnoseEmptyLookup 报 use of undeclared identifier。
// =============================================================================

struct A {
    int v;
    A() { v = 7; }
    int f() { return v; }
};

int main() {
    return f();     // 类外裸调用成员方法：f 在此不可见
}
