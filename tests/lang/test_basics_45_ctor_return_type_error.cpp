// =============================================================================
// tests/lang/test_basics_45_ctor_return_type_error.cpp
// 构造函数不得有返回类型（[class.ctor]/1）
// =============================================================================
// 预期行为：
//   minicc 拒收，rc=1，文案 `constructor cannot have a return type`（位置 1:16）
//   clang++-18 同位置同文案：constructor cannot have a return type
//
// 考察理论点：
//   · [class.ctor]/1："A constructor shall not have a return type." —— 声明符带
//     返回类型、名字又是类裸名（注入类名）时，它不是方法，是**非法的构造函数**。
//   · 为什么非要一条专门检查：合法构造函数在成员循环里走 parseConstructorDecl，
//     根本到不了方法分支；能到"方法分支 + 名字撞类裸名"的**只有非法写法**。
//     缺这条检查时它被当成普通 FunctionDecl，Sema 的「有无显式构造」判据只能靠
//     名字兜底拦下，诊断还落在链接期（`T::T` 未定义）—— BUGS.md B69。
//   · 对照 clang：ParseDeclarationSpecifiers 记下 DeclSpec 的构造函数说明符，
//     Sema::ActOnFunctionDeclarator 报错（clang/lib/Sema/SemaDecl.cpp）。
// =============================================================================

struct T {
    int T();        // 非法：构造函数不能有返回类型
};

int main() {
    T t;
    return 0;
}
