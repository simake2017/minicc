// =============================================================================
// 测试（正例）：内置 std shim 进解析期名字表（std 是真实命名空间层）
// =============================================================================
// 理论点：
//   · [basic.lookup.qual]/1：限定名 `std::false_type` 的首段 std 沿可见层链
//     由内向外找，末段只在 std 那层查；[basic.lookup.unqual]/7：首段外溯。
//   · 修前 std::false_type / std::true_type 只登记在符号表（registerBuiltins），
//     AST 没有对应声明 ⇒ seedNameScopes 灌不进名字表 ⇒ canonical 落空 ⇒ 靠
//     lookupVisibleType ④ 兜底按 m_currentNamespace 逐级拼候选名 ——
//     `namespace N { std::false_type f; }` 能过只是因为外溯到全局恰好拼出原样。
//   · 修后构造函数在名字表预置 std 命名空间层（与 std::declval 同一处），
//     shim 的名字归属由名字表回答（BUGS.md B94，docs/learn/83）。
//
// 预期行为（返回值编码期望，全对 rc=31）：
//   N::f 是 std::false_type ⇒ is_false_type 命中              +1
//   N::t 是 std::true_type  ⇒ is_true_type 命中               +2
//   namespace std 内短名 false_type 声明                       +4
//   namespace std 内短名 true_type 声明                        +8
//   N::Inner 内层命名空间里的 std::true_type                   +16
//
// 对照 clang：clang++-18 -std=c++20 编译本文件，退出码一致（31）。
//   （clang 需要真实 <type_traits>，用 __clang__ 条件编译对齐两边；
//    minicc 的内置 std 垫片不需要头文件。）
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_basics_69_builtin_std_scope) { minicc_gtest_body(); }
#endif
#ifdef __clang__
#include <type_traits>
#endif

namespace N {
    std::false_type f;
    std::true_type t;
    namespace Inner {
        std::true_type g;
    }
}

namespace std {
    false_type sf;
    true_type st;
}

// 两个不同名字的入口（不能用重载：自由函数重载的符号定名冲突是既有边界 B74）
int is_false_type(std::false_type&) { return 1; }
int is_true_type(std::true_type&)   { return 2; }

int main() {
    int rc = 0;
    if (is_false_type(N::f) == 1) rc = rc + 1;
    if (is_true_type(N::t) == 2) rc = rc + 2;
    if (is_false_type(std::sf) == 1) rc = rc + 4;
    if (is_true_type(std::st) == 2) rc = rc + 8;
    if (is_true_type(N::Inner::g) == 2) rc = rc + 16;
    return rc;
}
